// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "TermVTView.h"

#import <CoreText/CoreText.h>

#import "TermSSHSession.h"

#include <math.h>

typedef struct {
    int row, col;   // row: screen row, negative = scrollback (-1 newest)
} VPoint;

static int vpoint_cmp(VPoint a, VPoint b)
{
    if (a.row != b.row)
        return a.row < b.row ? -1 : 1;
    return a.col < b.col ? -1 : (a.col > b.col ? 1 : 0);
}

/// xterm 256-colour palette: 16 standard, 6x6x6 cube, 24 greys.
static NSColor *palette_color(int idx)
{
    static NSColor *table[256];
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        static const uint32_t base[16] = {
            0x000000, 0xcd0000, 0x00cd00, 0xcdcd00, 0x0000ee, 0xcd00cd, 0x00cdcd, 0xe5e5e5,
            0x7f7f7f, 0xff0000, 0x00ff00, 0xffff00, 0x5c5cff, 0xff00ff, 0x00ffff, 0xffffff,
        };
        static const int level[6] = {0, 95, 135, 175, 215, 255};
        for (int i = 0; i < 256; i++) {
            int r, g, b;
            if (i < 16) {
                r = (base[i] >> 16) & 0xff;
                g = (base[i] >> 8) & 0xff;
                b = base[i] & 0xff;
            } else if (i < 232) {
                int c = i - 16;
                r = level[c / 36];
                g = level[(c / 6) % 6];
                b = level[c % 6];
            } else {
                r = g = b = 8 + 10 * (i - 232);
            }
            table[i] = [NSColor colorWithSRGBRed:r / 255.0 green:g / 255.0 blue:b / 255.0 alpha:1];
        }
    });
    return table[idx & 0xff];
}

static NSColor *vt_color(uint32_t c, NSColor *fallback)
{
    switch (c >> 24) {
    case 1:
        return palette_color((int)(c & 0xff));
    case 2:
        return [NSColor colorWithSRGBRed:((c >> 16) & 0xff) / 255.0 green:((c >> 8) & 0xff) / 255.0
                                    blue:(c & 0xff) / 255.0 alpha:1];
    default:
        return fallback;
    }
}

@interface TermVTView () <NSTextInputClient>
@end

@implementation TermVTView {
    NSFont *_font, *_boldFont;
    CGFloat _cellW, _cellH, _ascent;
    int _rows, _cols;
    int _scrollOffset;          // 0 = live; n = n lines back into scrollback
    CGFloat _scrollAccum;
    uint8_t *_dirty;            // VT_SCREEN_MAX_DIM flags, allocated once
    int _lastCursorRow, _lastCursorCol;
    int _lastHistory;           // scrollback count at the last screen change
    unichar *_runBuf;           // 2 * VT_SCREEN_MAX_DIM, one text run, allocated once
    NSMutableDictionary<NSNumber *, NSDictionary *> *_attrCache;   // (colour, bold) -> text attrs
    NSString *_marked;          // input-method preedit, drawn at the cursor
    NSRange _markedSel;
    BOOL _selecting, _hasSelection;
    VPoint _selAnchor, _selEnd;
    VtCell *_snap;              // _snapRows * _snapCols visible cells, reallocated on grid change only
    int _snapRows, _snapCols;
    int _snapCursorRow, _snapCursorCol, _snapCursorVisible;
}

- (instancetype)initWithFrame:(NSRect)frame
{
    if ((self = [super initWithFrame:frame]))
        [self setupFont];
    return self;
}

- (instancetype)initWithCoder:(NSCoder *)coder
{
    if ((self = [super initWithCoder:coder]))
        [self setupFont];
    return self;
}

- (void)dealloc
{
    _session.onScreenChanged = nil;
    free(_dirty);
    free(_runBuf);
    free(_snap);
}

- (void)setupFont
{
    _font = [NSFont monospacedSystemFontOfSize:12 weight:NSFontWeightRegular]
        ?: [NSFont fontWithName:@"Menlo" size:12];
    _boldFont = [NSFont monospacedSystemFontOfSize:12 weight:NSFontWeightBold]
        ?: [NSFont fontWithName:@"Menlo-Bold" size:12] ?: _font;
    CTFontRef ct = (__bridge CTFontRef)_font;
    UniChar m = 'M';
    CGGlyph glyph = 0;
    CGSize advance = CGSizeZero;
    if (CTFontGetGlyphsForCharacters(ct, &m, &glyph, 1))
        CTFontGetAdvancesForGlyphs(ct, kCTFontOrientationHorizontal, &glyph, &advance, 1);
    _cellW = ceil(advance.width > 0 ? advance.width : 7);
    _ascent = ceil(CTFontGetAscent(ct));
    _cellH = ceil(CTFontGetAscent(ct) + CTFontGetDescent(ct) + CTFontGetLeading(ct));
    if (_cellH < 1)
        _cellH = 15;
    _dirty = calloc(VT_SCREEN_MAX_DIM, 1);
    if (!_runBuf)
        _runBuf = malloc(2 * VT_SCREEN_MAX_DIM * sizeof(unichar));
    _attrCache = [NSMutableDictionary dictionary];   // reset whenever the font changes
    _lastCursorCol = -1;
    _rows = _cols = 1;
    _lastCursorRow = -1;
}

- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)isOpaque { return YES; }

- (BOOL)becomeFirstResponder
{
    [self setNeedsDisplay:YES];
    return YES;
}

- (BOOL)resignFirstResponder
{
    [self dropComposition];
    [self setNeedsDisplay:YES];
    return YES;
}

#pragma mark - Session

- (void)setSession:(TermSSHSession *)session
{
    if (_session == session)
        return;
    _session.onScreenChanged = nil;
    [self dropComposition];
    _session = session;
    _scrollOffset = 0;
    _hasSelection = NO;
    __weak TermVTView *weakSelf = self;
    session.onScreenChanged = ^{ [weakSelf screenChanged]; };
    [self updateGrid:YES];
    [self refreshSnapshot:YES dirty:NULL];
    [self setNeedsDisplay:YES];
}

/// Copies the visible window (at _scrollOffset) into _snap: dirty rows only unless all.
/// drawRect reads _snap and never touches the session queue.
- (void)refreshSnapshot:(BOOL)all dirty:(const uint8_t *)dirty
{
    int rows = _rows, cols = _cols;
    if (!_snap || rows != _snapRows || cols != _snapCols) {
        free(_snap);
        _snap = calloc((size_t)rows * (size_t)cols, sizeof *_snap);
        _snapRows = _snap ? rows : 0;
        _snapCols = _snap ? cols : 0;
        all = YES;
    }
    if (!_snap || !_session)
        return;
    int off = _scrollOffset;
    [_session withScreen:^(VtScreen *s) {
        if (!s)
            return;
        int srows = vt_screen_rows(s), scols = vt_screen_cols(s);
        int n = scols < cols ? scols : cols;
        for (int y = 0; y < rows; y++) {
            if (!all && (y >= srows || !dirty[y]))
                continue;
            VtCell *dst = self->_snap + (size_t)y * (size_t)cols;
            const VtCell *src = y < srows ? vt_screen_row(s, y - off) : NULL;
            memset(dst, 0, (size_t)cols * sizeof *dst);
            if (src)
                memcpy(dst, src, (size_t)n * sizeof *dst);
        }
        int vis = 0;
        vt_screen_cursor(s, &self->_snapCursorRow, &self->_snapCursorCol, &vis);
        self->_snapCursorVisible = vis && vt_screen_mode(s, VT_MODE_CURSOR_VISIBLE);
    }];
}

- (void)invalidateCellRow:(int)row col:(int)col
{
    if (row < 0 || col < 0)
        return;
    // Two cells wide: the cursor may sit on a wide character.
    [self setNeedsDisplayInRect:NSMakeRect(col * _cellW, row * _cellH, 2 * _cellW, _cellH)];
}

- (void)screenChanged
{
    __block int count = 0, cursorRow = -1, cursorCol = -1, rows = 0, history = 0;
    [_session withScreen:^(VtScreen *s) {
        count = vt_screen_take_dirty(s, self->_dirty);
        int vis = 0;
        vt_screen_cursor(s, &cursorRow, &cursorCol, &vis);
        rows = vt_screen_rows(s);
        history = vt_screen_scrollback_count(s);
    }];
    BOOL historyMoved = history != _lastHistory;
    _lastHistory = history;
    [self refreshSnapshot:_scrollOffset != 0 dirty:_dirty];
    if (historyMoved && _hasSelection) {
        _hasSelection = NO;   // its coordinates no longer point at the same text
        [self setNeedsDisplay:YES];
    }
    if (_scrollOffset != 0) {
        [self setNeedsDisplay:YES];   // history shifts under the view: redraw all
        return;
    }
    NSRect b = self.bounds;
    for (int r = 0; r < rows && r < VT_SCREEN_MAX_DIM && count > 0; r++) {
        if (_dirty[r]) {
            [self setNeedsDisplayInRect:NSMakeRect(0, r * _cellH, b.size.width, _cellH)];
            count--;
        }
    }
    if (cursorRow != _lastCursorRow || cursorCol != _lastCursorCol) {
        // The preedit is drawn at the cursor: redraw its whole row when there is one.
        if (_marked.length) {
            [self setNeedsDisplayInRect:NSMakeRect(0, _lastCursorRow * _cellH, b.size.width, _cellH)];
            [self setNeedsDisplayInRect:NSMakeRect(0, cursorRow * _cellH, b.size.width, _cellH)];
        }
        [self invalidateCellRow:_lastCursorRow col:_lastCursorCol];
        [self invalidateCellRow:cursorRow col:cursorCol];
        _lastCursorRow = cursorRow;
        _lastCursorCol = cursorCol;
    }
}

#pragma mark - Geometry

- (void)setFrameSize:(NSSize)size
{
    [super setFrameSize:size];
    [self updateGrid:NO];
}

- (void)updateGrid:(BOOL)force
{
    NSSize size = self.bounds.size;
    int rows = (int)floor(size.height / _cellH), cols = (int)floor(size.width / _cellW);
    rows = rows < 1 ? 1 : (rows > VT_SCREEN_MAX_DIM ? VT_SCREEN_MAX_DIM : rows);
    cols = cols < 1 ? 1 : (cols > VT_SCREEN_MAX_DIM ? VT_SCREEN_MAX_DIM : cols);
    if (!force && rows == _rows && cols == _cols)
        return;
    _rows = rows;
    _cols = cols;
    [_session resizeRows:rows cols:cols];
    [self refreshSnapshot:YES dirty:NULL];
    [self setNeedsDisplay:YES];
}

- (VPoint)pointForEvent:(NSEvent *)event
{
    NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
    int r = (int)floor(p.y / _cellH), c = (int)floor(p.x / _cellW);
    r = r < 0 ? 0 : (r >= _rows ? _rows - 1 : r);
    c = c < 0 ? 0 : (c > _cols ? _cols : c);
    return (VPoint){r - _scrollOffset, c};
}

- (BOOL)isSelectedRow:(int)row col:(int)col
{
    if (!_hasSelection)
        return NO;
    VPoint a = _selAnchor, b = _selEnd;
    if (vpoint_cmp(a, b) > 0) {
        VPoint t = a;
        a = b;
        b = t;
    }
    VPoint p = {row, col};
    return vpoint_cmp(p, a) >= 0 && vpoint_cmp(p, b) < 0;
}

#pragma mark - Drawing

- (void)drawRect:(NSRect)dirtyRect
{
    NSColor *defFg = NSColor.textColor, *defBg = NSColor.textBackgroundColor;
    [defBg setFill];
    NSRectFill(dirtyRect);
    if (!_session)
        return;
    if (!_snap)
        return;
    int first = (int)floor(NSMinY(dirtyRect) / _cellH);
    int last = (int)ceil(NSMaxY(dirtyRect) / _cellH);
    if (first < 0)
        first = 0;
    BOOL focused = self.window.isKeyWindow && self.window.firstResponder == self;
    int cols = _snapCols, rows = _snapRows;
    for (int y = first; y < last && y < rows; y++) {
        int line = y - _scrollOffset;
        const VtCell *cells = _snap + (size_t)y * (size_t)cols;
        [self drawCells:cells count:cols line:line y:y fg:defFg bg:defBg];
        if (_scrollOffset == 0 && line == _snapCursorRow && _snapCursorVisible && _snapCursorCol < cols)
            [self drawCursor:&cells[_snapCursorCol] col:_snapCursorCol y:y focused:focused fg:defFg bg:defBg];
        if (_scrollOffset == 0 && line == _snapCursorRow && _marked.length)
            [self drawMarkedAtCol:_snapCursorCol y:y fg:defFg bg:defBg];
    }
}

/// Input-method preedit over the cells at the cursor, underlined.
- (void)drawMarkedAtCol:(int)col y:(int)y fg:(NSColor *)fg bg:(NSColor *)bg
{
    NSDictionary *attrs = [self attrsForColor:fg key:0 bold:NO];   // key 0 = default fg
    NSSize size = [_marked sizeWithAttributes:attrs];
    NSRect r = NSMakeRect(col * _cellW, y * _cellH, ceil(size.width), _cellH);
    [bg setFill];
    NSRectFill(r);
    [_marked drawAtPoint:r.origin withAttributes:attrs];
    [fg setFill];
    NSRectFill(NSMakeRect(r.origin.x, r.origin.y + _ascent + 1, r.size.width, 1));
}

- (void)resolveCell:(const VtCell *)c selected:(BOOL)selected defFg:(NSColor *)defFg defBg:(NSColor *)defBg
                 fg:(NSColor **)fg bg:(NSColor **)bg
{
    NSColor *f = vt_color(c->fg, defFg), *b = vt_color(c->bg, defBg);
    if (c->attr & VT_ATTR_INVERSE) {
        NSColor *t = f;
        f = b;
        b = t;
    }
    if (selected)
        b = NSColor.selectedTextBackgroundColor;
    *fg = f;
    *bg = b;
}

- (void)drawText:(NSString *)text x:(CGFloat)x y:(CGFloat)y color:(NSColor *)color bold:(BOOL)bold
{
    NSDictionary *attrs = @{NSFontAttributeName: bold ? _boldFont : _font,
                            NSForegroundColorAttributeName: color};
    [text drawAtPoint:NSMakePoint(x, y) withAttributes:attrs];
}

- (NSDictionary *)attrsForColor:(NSColor *)color key:(uint64_t)key bold:(BOOL)bold
{
    NSNumber *k = @(key | (bold ? (1ull << 40) : 0));
    NSDictionary *attrs = _attrCache[k];
    if (!attrs) {
        if (_attrCache.count >= 1024)
            [_attrCache removeAllObjects];   // truecolour output can mint many keys
        attrs = @{NSFontAttributeName: bold ? _boldFont : _font, NSForegroundColorAttributeName: color};
        _attrCache[k] = attrs;
    }
    return attrs;
}

/// One pass per run of cells with equal colours/attrs; wide and non-ASCII cells draw alone so
/// a fallback font's advance never shifts the columns after them. Runs are built in _runBuf.
- (void)drawCells:(const VtCell *)cells count:(int)cols line:(int)line y:(int)y
               fg:(NSColor *)defFg bg:(NSColor *)defBg
{
    CGFloat top = y * _cellH;
    int col = 0;
    while (col < cols) {
        const VtCell *c = &cells[col];
        if (c->attr & VT_ATTR_WIDE_TAIL) {
            col++;
            continue;
        }
        BOOL sel = [self isSelectedRow:line col:col];
        BOOL single = (c->attr & VT_ATTR_WIDE) || c->cp >= 0x80;
        int start = col, width = 0;
        NSUInteger len = 0;
        for (;;) {
            const VtCell *d = &cells[col];
            uint32_t cp = d->cp ? d->cp : ' ';
            if (cp < 0x20 || cp > 0x10ffff || (cp >= 0xd800 && cp < 0xe000))
                cp = ' ';
            if (cp > 0xffff) {
                cp -= 0x10000;
                _runBuf[len++] = (unichar)(0xd800 + (cp >> 10));
                _runBuf[len++] = (unichar)(0xdc00 + (cp & 0x3ff));
            } else {
                _runBuf[len++] = (unichar)cp;
            }
            int w = (d->attr & VT_ATTR_WIDE) && col + 1 < cols ? 2 : 1;
            width += w;
            col += w;
            if (single || col >= cols)
                break;
            const VtCell *n = &cells[col];
            if (n->fg != c->fg || n->bg != c->bg || n->attr != c->attr || n->cp >= 0x80
                || [self isSelectedRow:line col:col] != sel)
                break;
        }

        NSColor *fg, *bg;
        [self resolveCell:c selected:sel defFg:defFg defBg:defBg fg:&fg bg:&bg];
        // Cache key: the raw colour the text is drawn in (after INVERSE), bit 32 = default bg.
        BOOL inverse = (c->attr & VT_ATTR_INVERSE) != 0;
        uint32_t raw = inverse ? c->bg : c->fg;
        uint64_t key = (uint64_t)raw | ((inverse && raw == 0) ? (1ull << 32) : 0);
        NSRect r = NSMakeRect(start * _cellW, top, width * _cellW, _cellH);
        if (bg != defBg) {
            [bg setFill];
            NSRectFill(r);
        }
        NSString *text = [[NSString alloc] initWithCharacters:_runBuf length:len];
        [text drawAtPoint:NSMakePoint(r.origin.x, top)
           withAttributes:[self attrsForColor:fg key:key bold:(c->attr & VT_ATTR_BOLD) != 0]];
        if (c->attr & VT_ATTR_UNDERLINE) {
            [fg setFill];
            NSRectFill(NSMakeRect(r.origin.x, top + _ascent + 1, r.size.width, 1));
        }
    }
}

- (void)drawCursor:(const VtCell *)c col:(int)col y:(int)y focused:(BOOL)focused
                fg:(NSColor *)defFg bg:(NSColor *)defBg
{
    if (c->attr & VT_ATTR_WIDE_TAIL)
        return;
    int w = (c->attr & VT_ATTR_WIDE) ? 2 : 1;
    NSRect r = NSMakeRect(col * _cellW, y * _cellH, w * _cellW, _cellH);
    NSColor *fg, *bg;
    [self resolveCell:c selected:NO defFg:defFg defBg:defBg fg:&fg bg:&bg];
    if (focused) {
        [fg setFill];
        NSRectFill(r);
        uint32_t cp = c->cp > 0x20 ? c->cp : ' ';
        NSString *s = cp > 0xffff ? @" " : [NSString stringWithCharacters:(UniChar[]){(UniChar)cp} length:1];
        [self drawText:s x:r.origin.x y:r.origin.y color:bg bold:(c->attr & VT_ATTR_BOLD) != 0];
    } else {
        [fg setStroke];
        NSFrameRect(r);
    }
}

#pragma mark - Scrollback

- (void)scrollWheel:(NSEvent *)event
{
    if (!_session)
        return;
    CGFloat dy = event.hasPreciseScrollingDeltas ? event.scrollingDeltaY / _cellH : event.scrollingDeltaY;
    _scrollAccum += dy;
    int lines = (int)trunc(_scrollAccum);
    if (lines == 0)
        return;
    _scrollAccum -= lines;
    __block int history = 0;
    [_session withScreen:^(VtScreen *s) { history = vt_screen_scrollback_count(s); }];
    int off = _scrollOffset + lines;
    off = off < 0 ? 0 : (off > history ? history : off);
    if (off != _scrollOffset) {
        _scrollOffset = off;
        [self refreshSnapshot:YES dirty:NULL];
        [self setNeedsDisplay:YES];
    }
}

- (void)scrollToLive
{
    _scrollAccum = 0;
    if (_scrollOffset != 0) {
        _scrollOffset = 0;
        [self refreshSnapshot:YES dirty:NULL];
        [self setNeedsDisplay:YES];
    }
}

#pragma mark - Selection

- (void)mouseDown:(NSEvent *)event
{
    [self.window makeFirstResponder:self];
    _selAnchor = _selEnd = [self pointForEvent:event];
    _selecting = YES;
    if (_hasSelection) {
        _hasSelection = NO;
        [self setNeedsDisplay:YES];
    }
}

- (void)mouseDragged:(NSEvent *)event
{
    if (!_selecting)
        return;
    _selEnd = [self pointForEvent:event];
    _hasSelection = vpoint_cmp(_selAnchor, _selEnd) != 0;
    [self setNeedsDisplay:YES];
}

- (void)mouseUp:(NSEvent *)event
{
    (void)event;
    _selecting = NO;
}

- (NSString *)selectedText
{
    if (!_hasSelection || !_session)
        return nil;
    VPoint a = _selAnchor, b = _selEnd;
    if (vpoint_cmp(a, b) > 0) {
        VPoint t = a;
        a = b;
        b = t;
    }
    NSMutableArray<NSString *> *lines = [NSMutableArray array];
    [_session withScreen:^(VtScreen *s) {
        int cols = vt_screen_cols(s);
        for (int row = a.row; row <= b.row; row++) {
            const VtCell *cells = vt_screen_row(s, row);
            NSMutableString *line = [NSMutableString string];
            int from = row == a.row ? a.col : 0, to = row == b.row ? b.col : cols;
            for (int c = from; cells && c < to && c < cols; c++) {
                if (cells[c].attr & VT_ATTR_WIDE_TAIL)
                    continue;
                uint32_t cp = cells[c].cp ? cells[c].cp : ' ';
                NSString *ch = [[NSString alloc] initWithBytes:&cp length:4 encoding:NSUTF32LittleEndianStringEncoding];
                [line appendString:ch ?: @" "];
            }
            while ([line hasSuffix:@" "])
                [line deleteCharactersInRange:NSMakeRange(line.length - 1, 1)];
            [lines addObject:line];
        }
    }];
    return [lines componentsJoinedByString:@"\n"];
}

- (void)copy:(id)sender
{
    (void)sender;
    NSString *text = [self selectedText];
    if (!text)
        return;
    [NSPasteboard.generalPasteboard clearContents];
    [NSPasteboard.generalPasteboard setString:text forType:NSPasteboardTypeString];
}

- (void)paste:(id)sender
{
    (void)sender;
    NSString *text = [NSPasteboard.generalPasteboard stringForType:NSPasteboardTypeString];
    if (!text.length || !_session)
        return;
    text = [text stringByReplacingOccurrencesOfString:@"\r\n" withString:@"\r"];
    text = [text stringByReplacingOccurrencesOfString:@"\n" withString:@"\r"];
    // Never let pasted text end bracketed paste early.
    NSString *end = @"\x1b[201~";
    while ([text rangeOfString:end].location != NSNotFound)
        text = [text stringByReplacingOccurrencesOfString:end withString:@""];
    __block BOOL bracketed = NO;
    [_session withScreen:^(VtScreen *s) { bracketed = vt_screen_mode(s, VT_MODE_BRACKETED_PASTE) != 0; }];
    if (bracketed)
        text = [NSString stringWithFormat:@"\x1b[200~%@%@", text, end];
    [self scrollToLive];
    [_session sendBytes:[text dataUsingEncoding:NSUTF8StringEncoding]];
}

- (BOOL)validateMenuItem:(NSMenuItem *)item
{
    if (item.action == @selector(copy:))
        return _hasSelection;
    if (item.action == @selector(paste:))
        return _session != nil;
    return YES;
}

/// Cmd-C / Cmd-V also work when the app has no Edit menu.
- (BOOL)performKeyEquivalent:(NSEvent *)event
{
    if (self.window.firstResponder == self) {
        NSEventModifierFlags flags = event.modifierFlags & NSEventModifierFlagDeviceIndependentFlagsMask;
        if (flags == NSEventModifierFlagCommand) {
            NSString *k = event.charactersIgnoringModifiers.lowercaseString;
            if ([k isEqualToString:@"c"]) {
                [self copy:nil];
                return YES;
            }
            if ([k isEqualToString:@"v"]) {
                [self paste:nil];
                return YES;
            }
        }
    }
    return [super performKeyEquivalent:event];
}

#pragma mark - Keys

- (void)send:(const char *)s
{
    [_session sendBytes:[NSData dataWithBytes:s length:strlen(s)]];
}

- (void)keyDown:(NSEvent *)event
{
    NSEventModifierFlags flags = event.modifierFlags;
    if ((flags & NSEventModifierFlagCommand) || !_session) {
        [super keyDown:event];
        return;
    }
    [self scrollToLive];
    if (self.hasMarkedText) {
        [self interpretKeyEvents:@[event]];   // the input method owns the key while composing
        return;
    }
    NSString *raw = event.charactersIgnoringModifiers;
    unichar k = raw.length ? [raw characterAtIndex:0] : 0;
    __block BOOL appCursor = NO;
    [_session withScreen:^(VtScreen *s) { appCursor = vt_screen_mode(s, VT_MODE_APP_CURSOR) != 0; }];

    if ((event.keyCode == 48 && (flags & NSEventModifierFlagShift)) || k == 0x19) {
        [self send:"\x1b[Z"];   // Shift+Tab (back-tab)
        return;
    }
    switch (k) {
    case NSUpArrowFunctionKey: [self send:appCursor ? "\x1bOA" : "\x1b[A"]; return;
    case NSDownArrowFunctionKey: [self send:appCursor ? "\x1bOB" : "\x1b[B"]; return;
    case NSRightArrowFunctionKey: [self send:appCursor ? "\x1bOC" : "\x1b[C"]; return;
    case NSLeftArrowFunctionKey: [self send:appCursor ? "\x1bOD" : "\x1b[D"]; return;
    case NSHomeFunctionKey: [self send:"\x1b[H"]; return;
    case NSEndFunctionKey: [self send:"\x1b[F"]; return;
    case NSPageUpFunctionKey: [self send:"\x1b[5~"]; return;
    case NSPageDownFunctionKey: [self send:"\x1b[6~"]; return;
    case NSDeleteFunctionKey: [self send:"\x1b[3~"]; return;
    case NSF1FunctionKey: [self send:"\x1bOP"]; return;
    case NSF2FunctionKey: [self send:"\x1bOQ"]; return;
    case NSF3FunctionKey: [self send:"\x1bOR"]; return;
    case NSF4FunctionKey: [self send:"\x1bOS"]; return;
    case NSF5FunctionKey: [self send:"\x1b[15~"]; return;
    case NSF6FunctionKey: [self send:"\x1b[17~"]; return;
    case NSF7FunctionKey: [self send:"\x1b[18~"]; return;
    case NSF8FunctionKey: [self send:"\x1b[19~"]; return;
    case NSF9FunctionKey: [self send:"\x1b[20~"]; return;
    case NSF10FunctionKey: [self send:"\x1b[21~"]; return;
    case NSF11FunctionKey: [self send:"\x1b[23~"]; return;
    case NSF12FunctionKey: [self send:"\x1b[24~"]; return;
    case 0x1b: [self send:"\x1b"]; return;
    default: break;
    }

    if (flags & NSEventModifierFlagControl) {
        unichar c = k;
        if (c >= 'A' && c <= 'Z')
            c += 'a' - 'A';
        char b = 0;
        BOOL ok = YES;
        if (c >= 'a' && c <= 'z')
            b = (char)(c - 'a' + 1);
        else if (c == '[')
            b = 0x1b;
        else if (c == '\\')
            b = 0x1c;
        else if (c == ']')
            b = 0x1d;
        else if (c == ' ' || c == '@' || c == '2')
            b = 0;
        else
            ok = NO;
        if (ok) {
            [_session sendBytes:[NSData dataWithBytes:&b length:1]];
            return;
        }
    }

    if (self.optionAsMeta && (flags & NSEventModifierFlagOption) && raw.length) {
        NSMutableData *d = [NSMutableData dataWithBytes:"\x1b" length:1];
        [d appendData:[raw dataUsingEncoding:NSUTF8StringEncoding]];
        [_session sendBytes:d];
        return;
    }

    // Everything else (text, Return, Tab, Backspace) goes through the input system, so input
    // methods such as Vietnamese Telex compose before anything reaches the host.
    [self interpretKeyEvents:@[event]];
}

#pragma mark - NSTextInputClient

static NSString *plain_string(id string)
{
    return [string isKindOfClass:NSAttributedString.class] ? [(NSAttributedString *)string string] : string;
}

- (void)insertText:(id)string replacementRange:(NSRange)range
{
    (void)range;
    NSString *text = plain_string(string);
    [self clearMarked];
    [self scrollToLive];
    NSData *d = [text dataUsingEncoding:NSUTF8StringEncoding];
    if (d.length)
        [_session sendBytes:d];
}

- (void)doCommandBySelector:(SEL)selector
{
    const char *seq = NULL;
    if (selector == @selector(insertNewline:))
        seq = "\r";
    else if (selector == @selector(insertTab:))
        seq = "\t";
    else if (selector == @selector(insertBacktab:))
        seq = "\x1b[Z";
    else if (selector == @selector(deleteBackward:))
        seq = "\x7f";
    else if (selector == @selector(cancelOperation:))
        seq = "\x1b";
    if (!seq)
        return;   // other editing commands mean nothing to a terminal: ignore, no beep
    [self scrollToLive];
    [self send:seq];
}

- (void)setMarkedText:(id)string selectedRange:(NSRange)selected replacementRange:(NSRange)range
{
    (void)range;
    NSString *text = plain_string(string);
    _marked = text.length ? [text copy] : nil;
    _markedSel = selected;
    [self invalidateCursorRow];
}

/// Ends any input-method composition (focus loss, session switch).
- (void)dropComposition
{
    [self.inputContext discardMarkedText];
    [self clearMarked];
}

- (void)clearMarked
{
    if (!_marked)
        return;
    _marked = nil;
    [self invalidateCursorRow];
}

- (void)invalidateCursorRow
{
    if (_lastCursorRow >= 0)
        [self setNeedsDisplayInRect:NSMakeRect(0, _lastCursorRow * _cellH, self.bounds.size.width, _cellH)];
    else
        [self setNeedsDisplay:YES];
}

- (void)unmarkText { [self clearMarked]; }
- (BOOL)hasMarkedText { return _marked.length > 0; }
- (NSRange)markedRange { return _marked.length ? NSMakeRange(0, _marked.length) : NSMakeRange(NSNotFound, 0); }
- (NSRange)selectedRange { return _marked.length ? _markedSel : NSMakeRange(NSNotFound, 0); }
- (NSArray<NSAttributedStringKey> *)validAttributesForMarkedText { return @[]; }
- (NSUInteger)characterIndexForPoint:(NSPoint)point { (void)point; return NSNotFound; }

- (NSAttributedString *)attributedSubstringForProposedRange:(NSRange)range actualRange:(NSRangePointer)actual
{
    (void)range;
    (void)actual;
    return nil;
}

- (NSRect)firstRectForCharacterRange:(NSRange)range actualRange:(NSRangePointer)actual
{
    (void)range;
    (void)actual;
    __block int row = 0, col = 0;
    [_session withScreen:^(VtScreen *s) {
        int vis = 0;
        vt_screen_cursor(s, &row, &col, &vis);
    }];
    NSRect r = NSMakeRect(col * _cellW, (row + _scrollOffset) * _cellH, _cellW, _cellH);
    if (!self.window)
        return r;
    return [self.window convertRectToScreen:[self convertRect:r toView:nil]];
}

@end
