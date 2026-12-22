// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "ClipPicker.h"
#include "Strings.h"
#include "resource.h"

#include <algorithm>
#include <ctime>
#include <cwchar>

extern "C" {
#include "clip_format.h"
#include "clip_search.h"
#include "clip_text.h"
}

namespace tmt {
namespace {
constexpr wchar_t kClass[] = L"TMTClipPicker";
constexpr int kChipCount = 5;
// Filter chips: all kinds, then one kind each.
constexpr ClipKind kChipKinds[kChipCount] = { CLIP_KIND_TEXT, CLIP_KIND_TEXT, CLIP_KIND_LINK, CLIP_KIND_IMAGE,
                                              CLIP_KIND_FILE };
constexpr UINT kChipStrings[kChipCount] = { IDS_CLIP_KIND_ALL, IDS_CLIP_KIND_TEXT, IDS_CLIP_KIND_LINK,
                                            IDS_CLIP_KIND_IMAGE, IDS_CLIP_KIND_FILE };
constexpr size_t kMaxDrawChars = 600;   // a card never shows more text than this

constexpr COLORREF kPanel = RGB(0x20, 0x21, 0x24);
constexpr COLORREF kPanelEdge = RGB(0x3c, 0x40, 0x43);
constexpr COLORREF kCard = RGB(0x2d, 0x2e, 0x31);
constexpr COLORREF kCardEdge = RGB(0x44, 0x47, 0x4b);
constexpr COLORREF kField = RGB(0x17, 0x18, 0x1a);
constexpr COLORREF kText = RGB(0xe8, 0xea, 0xed);
constexpr COLORREF kDim = RGB(0x9a, 0xa0, 0xa6);
constexpr COLORREF kAccent = RGB(0x4c, 0x8d, 0xff);
constexpr COLORREF kNote = RGB(0xfd, 0xd6, 0x63);

// Popup menu commands of a card (returned by TrackPopupMenu, never sent to the host).
enum CardCommand : UINT { kCmdPaste = 1, kCmdCopy, kCmdPin, kCmdNote, kCmdDelete };

COLORREF KindColor(ClipKind kind)
{
    switch (kind) {
    case CLIP_KIND_LINK: return RGB(0xc5, 0x8a, 0xf9);
    case CLIP_KIND_IMAGE: return RGB(0x81, 0xc9, 0x95);
    case CLIP_KIND_FILE: return RGB(0xfc, 0xad, 0x70);
    default: return RGB(0x8a, 0xb4, 0xf8);
    }
}

UINT KindString(ClipKind kind)
{
    switch (kind) {
    case CLIP_KIND_LINK: return IDS_CLIP_KIND_LINK;
    case CLIP_KIND_IMAGE: return IDS_CLIP_KIND_IMAGE;
    case CLIP_KIND_FILE: return IDS_CLIP_KIND_FILE;
    default: return IDS_CLIP_KIND_TEXT;
    }
}

// A string resource with one %d.
std::wstring Counted(UINT id, uint32_t value)
{
    wchar_t text[96];
    if (std::swprintf(text, 96, LoadStr(id).c_str(), static_cast<int>(value)) < 0)
        return std::wstring();
    return text;
}

std::wstring WindowText(HWND window)
{
    wchar_t text[512] = {};
    GetWindowTextW(window, text, 512);
    return text;
}

void DrawLine(HDC dc, const std::wstring &text, RECT rect, HFONT font, COLORREF color, UINT format)
{
    HGDIOBJ old = SelectObject(dc, font);
    SetTextColor(dc, color);
    DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &rect,
              format | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
    SelectObject(dc, old);
}

int TextWidth(HDC dc, const std::wstring &text, HFONT font)
{
    HGDIOBJ old = SelectObject(dc, font);
    SIZE size = {};
    GetTextExtentPoint32W(dc, text.c_str(), static_cast<int>(text.size()), &size);
    SelectObject(dc, old);
    return size.cx;
}

void RoundBox(HDC dc, const RECT &rect, int radius, COLORREF fill, COLORREF edge, int edge_width)
{
    HBRUSH brush = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_INSIDEFRAME, edge_width, edge);
    HGDIOBJ old_brush = SelectObject(dc, brush);
    HGDIOBJ old_pen = SelectObject(dc, pen);
    RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, radius, radius);
    SelectObject(dc, old_pen);
    SelectObject(dc, old_brush);
    DeleteObject(pen);
    DeleteObject(brush);
}
}

bool ClipPicker::Show(HWND owner, ClipPickerDelegate *delegate)
{
    Close();
    if (!delegate)
        return false;
    delegate_ = delegate;

    WNDCLASSW wc = {};
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kClass;
    RegisterClassW(&wc);

    POINT cursor = {};
    GetCursorPos(&cursor);
    MONITORINFO mi = { sizeof(mi) };
    GetMonitorInfoW(MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST), &mi);
    std::wstring title = LoadStr(IDS_CLIP_PICKER_TITLE);
    // Created on the target monitor first so the window reports that monitor's DPI.
    window_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kClass, title.c_str(), WS_POPUP | WS_CLIPCHILDREN,
                              mi.rcWork.left, mi.rcWork.top, 16, 16, owner, nullptr, wc.hInstance, this);
    if (!window_) {
        delegate_ = nullptr;
        return false;
    }
    dpi_ = std::max(96, static_cast<int>(GetDpiForWindow(window_)));
    CreateFonts();
    edit_brush_ = CreateSolidBrush(kField);
    for (int i = 0; i < kChipCount; i++)
        chip_text_[i] = LoadStr(kChipStrings[i]);
    placeholder_ = LoadStr(IDS_CLIP_PICKER_SEARCH);

    const int margin = Px(12);
    const int width = std::max(Px(320), static_cast<int>(mi.rcWork.right - mi.rcWork.left) - 2 * margin);
    const int height = Px(300);
    SetWindowPos(window_, HWND_TOPMOST, mi.rcWork.left + margin, mi.rcWork.bottom - margin - height, width, height,
                 SWP_NOACTIVATE);
    Layout();
    const int inset = Px(8);
    const int line = Px(18);
    search_ = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, search_box_.left + inset,
                              (search_box_.top + search_box_.bottom - line) / 2,
                              search_box_.right - search_box_.left - 2 * inset, line, window_, nullptr, wc.hInstance,
                              nullptr);
    if (!search_) {
        Close();
        return false;
    }
    SendMessageW(search_, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    SendMessageW(search_, EM_LIMITTEXT, 200, 0);
    SetWindowLongPtrW(search_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    search_proc_ = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrW(search_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(SearchProc)));

    rows_ = delegate_->ClipRows();
    Filter(0, 0);
    ShowWindow(window_, SW_SHOW);
    SetForegroundWindow(window_);
    SetFocus(search_);
    return true;
}

void ClipPicker::Close()
{
    if (!window_)
        return;
    if (note_ && delegate_)
        delegate_->ClipSetNote(note_id_, WindowText(note_));   // a note being typed is kept
    HWND window = window_;
    window_ = nullptr;   // messages sent while the window goes away must not re-enter
    search_ = nullptr;
    note_ = nullptr;
    DestroyWindow(window);
    for (HFONT *font : { &font_, &font_bold_, &font_small_, &font_mono_ }) {
        if (*font)
            DeleteObject(*font);
        *font = nullptr;
    }
    if (edit_brush_)
        DeleteObject(edit_brush_);
    edit_brush_ = nullptr;
    for (auto &entry : thumbs_) {
        if (entry.second.bitmap)
            DeleteObject(entry.second.bitmap);
    }
    thumbs_.clear();
    rows_.clear();
    shown_.clear();
    delegate_ = nullptr;
    scroll_ = 0;
    chip_ = 0;
    selected_ = 0;
    hint_id_ = 0;
    note_id_ = 0;
}

void ClipPicker::Reload()
{
    if (!window_ || !delegate_ || note_)
        return;   // while a note is typed the cards stay put; closing the editor reloads
    const ClipPickerRow *row = Selected();
    uint64_t keep = row ? row->id : 0;
    size_t index = selected_;
    rows_ = delegate_->ClipRows();
    Filter(keep, index);
}

void ClipPicker::CreateFonts()
{
    NONCLIENTMETRICSW metrics = {};
    metrics.cbSize = sizeof(metrics);
    LOGFONTW base = {};
    if (SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, static_cast<UINT>(dpi_))) {
        base = metrics.lfMessageFont;
    } else {
        base.lfHeight = -Px(12);
        wcscpy_s(base.lfFaceName, L"Segoe UI");
    }
    font_ = CreateFontIndirectW(&base);
    LOGFONTW bold = base;
    bold.lfWeight = FW_SEMIBOLD;
    font_bold_ = CreateFontIndirectW(&bold);
    LOGFONTW small_font = base;
    small_font.lfHeight = base.lfHeight * 88 / 100;
    font_small_ = CreateFontIndirectW(&small_font);
    LOGFONTW mono = small_font;
    mono.lfPitchAndFamily = FIXED_PITCH | FF_MODERN;
    wcscpy_s(mono.lfFaceName, L"Consolas");
    font_mono_ = CreateFontIndirectW(&mono);
}

void ClipPicker::Layout()
{
    RECT rc;
    GetClientRect(window_, &rc);
    const int pad = Px(12);
    search_box_ = { pad, pad, pad + Px(280), pad + Px(30) };
    HDC dc = GetDC(window_);
    int x = search_box_.right + Px(12);
    for (int i = 0; i < kChipCount; i++) {
        int w = TextWidth(dc, chip_text_[i], font_) + Px(24);
        chips_[i] = { x, pad + Px(2), x + w, pad + Px(28) };
        x += w + Px(6);
    }
    ReleaseDC(window_, dc);
    hint_rect_ = { pad, rc.bottom - pad - Px(18), rc.right - pad, rc.bottom - pad };
    strip_ = { pad, search_box_.bottom + Px(10), rc.right - pad, hint_rect_.top - Px(8) };
    card_width_ = Px(230);
    card_gap_ = Px(12);
}

void ClipPicker::Filter(uint64_t keep_id, size_t fallback_index)
{
    std::string utf8 = WideToUtf8(WindowText(search_));
    ClipSearchQuery query;
    clip_search_parse(&query, utf8.c_str(), utf8.size());

    shown_.clear();
    selected_ = 0;
    bool kept = false;
    for (size_t i = 0; i < rows_.size(); i++) {
        const ClipPickerRow &row = rows_[i];
        if (chip_ != 0 && row.kind != kChipKinds[chip_])
            continue;
        if (!clip_search_match(&query, row.kind, row.folded.c_str(), row.folded.size()))
            continue;
        if (keep_id != 0 && row.id == keep_id) {
            selected_ = shown_.size();
            kept = true;
        }
        shown_.push_back(i);
    }
    if (!kept && !shown_.empty())
        selected_ = std::min(fallback_index, shown_.size() - 1);
    ClampScroll();
    EnsureVisible();
    InvalidateRect(window_, nullptr, FALSE);
}

RECT ClipPicker::CardRect(size_t index) const
{
    int left = strip_.left + static_cast<int>(index) * (card_width_ + card_gap_) - scroll_;
    return { left, strip_.top, left + card_width_, strip_.bottom };
}

RECT ClipPicker::NoteRect(const RECT &card) const
{
    const int pad = Px(10);
    int footer_top = card.bottom - pad - Px(16);
    return { card.left + pad, footer_top - Px(22), card.right - pad, footer_top - Px(4) };
}

int ClipPicker::HitCard(POINT pt) const
{
    if (!PtInRect(&strip_, pt))
        return -1;
    for (size_t i = 0; i < shown_.size(); i++) {
        RECT card = CardRect(i);
        if (PtInRect(&card, pt))
            return static_cast<int>(i);
    }
    return -1;
}

int ClipPicker::HitChip(POINT pt) const
{
    for (int i = 0; i < kChipCount; i++) {
        if (PtInRect(&chips_[i], pt))
            return i;
    }
    return -1;
}

const ClipPickerRow *ClipPicker::Selected() const
{
    return selected_ < shown_.size() ? &rows_[shown_[selected_]] : nullptr;
}

void ClipPicker::ClampScroll()
{
    int total = static_cast<int>(shown_.size()) * (card_width_ + card_gap_) - card_gap_;
    int limit = std::max(0, total - static_cast<int>(strip_.right - strip_.left));
    scroll_ = std::min(std::max(scroll_, 0), limit);
}

void ClipPicker::EnsureVisible()
{
    if (selected_ >= shown_.size())
        return;
    RECT card = CardRect(selected_);
    if (card.left < strip_.left)
        scroll_ -= strip_.left - card.left;
    else if (card.right > strip_.right)
        scroll_ += card.right - strip_.right;
    ClampScroll();
}

void ClipPicker::Select(size_t index)
{
    if (shown_.empty())
        return;
    selected_ = std::min(index, shown_.size() - 1);
    hint_id_ = 0;
    EnsureVisible();
    InvalidateRect(window_, nullptr, FALSE);
}

void ClipPicker::MoveSelection(int delta)
{
    if (shown_.empty())
        return;
    long long next = static_cast<long long>(selected_) + delta;
    long long last = static_cast<long long>(shown_.size()) - 1;
    Select(static_cast<size_t>(std::min(std::max(next, 0LL), last)));
}

void ClipPicker::SetChip(int chip)
{
    chip = std::min(std::max(chip, 0), kChipCount - 1);
    if (chip == chip_)
        return;
    const ClipPickerRow *row = Selected();
    uint64_t keep = row ? row->id : 0;
    chip_ = chip;
    scroll_ = 0;
    Filter(keep, 0);
}

void ClipPicker::SetHint(UINT string_id)
{
    hint_id_ = string_id;
    InvalidateRect(window_, &hint_rect_, FALSE);
}

void ClipPicker::Pick(bool paste)
{
    const ClipPickerRow *row = Selected();
    if (!row || !delegate_)
        return;
    uint64_t id = row->id;
    ClipPickerDelegate *delegate = delegate_;
    if (paste) {
        Close();
        delegate->ClipPick(id, true);
        return;
    }
    delegate->ClipPick(id, false);
    Reload();
    SetHint(IDS_CLIP_HINT_COPIED);
}

void ClipPicker::DeleteSelected()
{
    const ClipPickerRow *row = Selected();
    if (!row || !delegate_)
        return;
    uint64_t id = row->id;
    if (!delegate_->ClipDelete(id)) {
        SetHint(IDS_CLIP_PICKER_UNPIN_HINT);
        return;
    }
    auto thumb = thumbs_.find(id);
    if (thumb != thumbs_.end()) {
        if (thumb->second.bitmap)
            DeleteObject(thumb->second.bitmap);
        thumbs_.erase(thumb);
    }
    size_t index = selected_;
    rows_ = delegate_->ClipRows();
    hint_id_ = 0;
    Filter(0, index);
}

void ClipPicker::TogglePin()
{
    const ClipPickerRow *row = Selected();
    if (!row || !delegate_)
        return;
    delegate_->ClipSetPinned(row->id, !row->pinned);
    hint_id_ = 0;
    Reload();
}

void ClipPicker::BeginNote()
{
    const ClipPickerRow *row = Selected();
    if (!row || note_)
        return;
    EnsureVisible();
    RECT rect = NoteRect(CardRect(selected_));
    note_ = CreateWindowExW(0, L"EDIT", row->note.c_str(), WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, rect.left,
                            rect.top, rect.right - rect.left, rect.bottom - rect.top, window_, nullptr,
                            GetModuleHandleW(nullptr), nullptr);
    if (!note_)
        return;
    note_id_ = row->id;
    SendMessageW(note_, WM_SETFONT, reinterpret_cast<WPARAM>(font_small_), TRUE);
    SendMessageW(note_, EM_LIMITTEXT, CLIP_NOTE_MAX_CHARS, 0);
    SetWindowLongPtrW(note_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    note_proc_ = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrW(note_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(NoteProc)));
    SendMessageW(note_, EM_SETSEL, 0, -1);
    SetFocus(note_);
    SetHint(IDS_CLIP_HINT_NOTE);
    InvalidateRect(window_, nullptr, FALSE);
}

void ClipPicker::EndNote(bool save)
{
    if (!note_)
        return;
    HWND edit = note_;
    std::wstring text = WindowText(edit);
    note_ = nullptr;
    DestroyWindow(edit);
    if (save && delegate_)
        delegate_->ClipSetNote(note_id_, text);
    note_id_ = 0;
    hint_id_ = 0;
    if (!window_)
        return;
    SetFocus(search_);
    Reload();
}

void ClipPicker::ShowMenu(POINT screen)
{
    const ClipPickerRow *row = Selected();
    if (!row)
        return;
    HMENU menu = CreatePopupMenu();
    if (!menu)
        return;
    AppendMenuW(menu, MF_STRING, kCmdPaste, LoadStr(IDS_CLIP_ACTION_PASTE).c_str());
    AppendMenuW(menu, MF_STRING, kCmdCopy, LoadStr(IDS_CLIP_ACTION_COPY).c_str());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kCmdPin, LoadStr(row->pinned ? IDS_CLIP_ACTION_UNPIN : IDS_CLIP_ACTION_PIN).c_str());
    AppendMenuW(menu, MF_STRING, kCmdNote,
                LoadStr(row->note.empty() ? IDS_CLIP_ACTION_NOTE_ADD : IDS_CLIP_ACTION_NOTE_EDIT).c_str());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kCmdDelete, LoadStr(IDS_CLIP_ACTION_DELETE).c_str());
    UINT command = static_cast<UINT>(TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, screen.x,
                                                    screen.y, 0, window_, nullptr));
    DestroyMenu(menu);
    if (!window_)
        return;   // closed while the menu was up
    switch (command) {
    case kCmdPaste: Pick(true); break;
    case kCmdCopy: Pick(false); break;
    case kCmdPin: TogglePin(); break;
    case kCmdNote: BeginNote(); break;
    case kCmdDelete: DeleteSelected(); break;
    default: break;
    }
}

const ClipPicker::Thumb &ClipPicker::ThumbFor(const ClipPickerRow &row, int max_width, int max_height)
{
    auto found = thumbs_.find(row.id);
    if (found != thumbs_.end())
        return found->second;
    Thumb thumb;   // a failed decode is remembered too, so it is not retried on every paint
    if (delegate_ && max_width > 0 && max_height > 0)
        thumb.bitmap = delegate_->ClipThumbnail(row.id, max_width, max_height, &thumb.size);
    return thumbs_.emplace(row.id, thumb).first->second;
}

std::wstring ClipPicker::AgeText(const ClipPickerRow &row) const
{
    uint32_t value = 0;
    switch (clip_format_age(row.created, static_cast<int64_t>(std::time(nullptr)), &value)) {
    case CLIP_AGE_MINUTES: return Counted(IDS_CLIP_AGE_MINUTES, value);
    case CLIP_AGE_HOURS: return Counted(IDS_CLIP_AGE_HOURS, value);
    case CLIP_AGE_DAYS: return Counted(IDS_CLIP_AGE_DAYS, value);
    default: return LoadStr(IDS_CLIP_AGE_NOW);
    }
}

std::wstring ClipPicker::DetailText(const ClipPickerRow &row) const
{
    if (row.kind == CLIP_KIND_FILE)
        return row.chars == 1 ? LoadStr(IDS_CLIP_CARD_FILE_ONE) : Counted(IDS_CLIP_CARD_FILES, row.chars);
    if (row.kind == CLIP_KIND_IMAGE) {
        char size[24] = "";
        clip_format_bytes(row.bytes, size, sizeof(size));
        wchar_t text[96];
        std::swprintf(text, 96, L"%u \u00d7 %u \u00b7 %hs", row.width, row.height, size);
        return text;
    }
    std::wstring text = Counted(IDS_CLIP_CARD_CHARS, row.chars);
    if (row.lines > 1)
        text += L" \u00b7 " + Counted(IDS_CLIP_CARD_LINES, row.lines);
    return text;
}

void ClipPicker::PaintChips(HDC dc)
{
    for (int i = 0; i < kChipCount; i++) {
        bool on = i == chip_;
        RoundBox(dc, chips_[i], Px(13), on ? kAccent : kCard, on ? kAccent : kCardEdge, 1);
        DrawLine(dc, chip_text_[i], chips_[i], font_, on ? RGB(0xff, 0xff, 0xff) : kDim, DT_CENTER);
    }
}

void ClipPicker::PaintCard(HDC dc, const RECT &card, const ClipPickerRow &row, bool selected)
{
    const int pad = Px(10);
    RoundBox(dc, card, Px(12), kCard, selected ? kAccent : kCardEdge, selected ? Px(2) : 1);

    // Header: kind on the left, "Pinned" and the age on the right.
    RECT header = { card.left + pad, card.top + pad, card.right - pad, card.top + pad + Px(18) };
    std::wstring kind = LoadStr(KindString(row.kind));
    std::wstring age = AgeText(row);
    if (row.pinned)
        age = LoadStr(IDS_CLIP_CARD_PINNED) + L" \u00b7 " + age;
    int age_width = std::min(TextWidth(dc, age, font_small_), static_cast<int>(header.right - header.left) / 2 + Px(30));
    RECT age_rect = { header.right - age_width, header.top, header.right, header.bottom };
    RECT kind_rect = { header.left, header.top, age_rect.left - Px(6), header.bottom };
    DrawLine(dc, kind, kind_rect, font_bold_, KindColor(row.kind), DT_LEFT);
    DrawLine(dc, age, age_rect, font_small_, row.pinned ? kNote : kDim, DT_RIGHT);

    // Footer: where it came from on the left, what it is on the right.
    RECT footer = { card.left + pad, card.bottom - pad - Px(16), card.right - pad, card.bottom - pad };
    std::wstring detail = DetailText(row);
    int detail_width = std::min(TextWidth(dc, detail, font_small_), static_cast<int>(footer.right - footer.left));
    RECT detail_rect = { footer.right - detail_width, footer.top, footer.right, footer.bottom };
    RECT source_rect = { footer.left, footer.top, detail_rect.left - Px(8), footer.bottom };
    DrawLine(dc, detail, detail_rect, font_small_, kDim, DT_RIGHT);
    if (source_rect.right > source_rect.left + Px(20))
        DrawLine(dc, row.source, source_rect, font_small_, kDim, DT_LEFT);

    bool editing = note_ && note_id_ == row.id;
    RECT note = NoteRect(card);
    bool has_note = !row.note.empty() || editing;
    if (editing) {
        RECT box = { note.left - Px(3), note.top - Px(2), note.right + Px(3), note.bottom + Px(2) };
        RoundBox(dc, box, Px(4), kField, kAccent, 1);
    } else if (has_note) {
        DrawLine(dc, row.note, note, font_small_, kNote, DT_LEFT);
    }

    RECT body = { card.left + pad, header.bottom + Px(6), card.right - pad,
                  (has_note ? note.top : footer.top) - Px(6) };
    if (body.bottom <= body.top)
        return;
    if (row.kind == CLIP_KIND_IMAGE) {
        const Thumb &thumb = ThumbFor(row, body.right - body.left, body.bottom - body.top);
        if (thumb.bitmap) {
            HDC source = CreateCompatibleDC(dc);
            HGDIOBJ old = SelectObject(source, thumb.bitmap);
            BLENDFUNCTION blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
            int w = std::min(static_cast<int>(thumb.size.cx), static_cast<int>(body.right - body.left));
            int h = std::min(static_cast<int>(thumb.size.cy), static_cast<int>(body.bottom - body.top));
            AlphaBlend(dc, (body.left + body.right - w) / 2, (body.top + body.bottom - h) / 2, w, h, source, 0, 0, w,
                       h, blend);
            SelectObject(source, old);
            DeleteDC(source);
        }
        return;
    }
    HGDIOBJ old = SelectObject(dc, row.code ? font_mono_ : font_);
    SetTextColor(dc, row.kind == CLIP_KIND_LINK ? KindColor(CLIP_KIND_LINK) : kText);
    DrawTextW(dc, row.text.c_str(), static_cast<int>(std::min(row.text.size(), kMaxDrawChars)), &body,
              DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX | DT_END_ELLIPSIS | DT_EXPANDTABS);
    SelectObject(dc, old);
}

void ClipPicker::Paint(HDC target)
{
    RECT rc;
    GetClientRect(window_, &rc);
    HDC dc = CreateCompatibleDC(target);
    HBITMAP surface = CreateCompatibleBitmap(target, rc.right, rc.bottom);
    if (!dc || !surface) {
        if (surface)
            DeleteObject(surface);
        if (dc)
            DeleteDC(dc);
        return;
    }
    HGDIOBJ old_surface = SelectObject(dc, surface);
    SetBkMode(dc, TRANSPARENT);

    HBRUSH panel = CreateSolidBrush(kPanel);
    HBRUSH edge = CreateSolidBrush(kPanelEdge);
    FillRect(dc, &rc, panel);
    FrameRect(dc, &rc, edge);
    DeleteObject(edge);
    DeleteObject(panel);

    RoundBox(dc, search_box_, Px(8), kField, kCardEdge, 1);
    PaintChips(dc);

    if (shown_.empty()) {
        DrawLine(dc, LoadStr(rows_.empty() ? IDS_CLIP_PICKER_EMPTY : IDS_CLIP_PICKER_NO_RESULTS), strip_, font_, kDim,
                 DT_CENTER);
    } else {
        int saved = SaveDC(dc);
        IntersectClipRect(dc, strip_.left, strip_.top, strip_.right, strip_.bottom);
        for (size_t i = 0; i < shown_.size(); i++) {
            RECT card = CardRect(i);
            if (card.right <= strip_.left)
                continue;
            if (card.left >= strip_.right)
                break;
            PaintCard(dc, card, rows_[shown_[i]], i == selected_);
        }
        RestoreDC(dc, saved);
    }
    DrawLine(dc, LoadStr(hint_id_ ? hint_id_ : static_cast<UINT>(IDS_CLIP_HINT_KEYS)), hint_rect_, font_small_,
             hint_id_ ? kNote : kDim, DT_LEFT);

    BitBlt(target, 0, 0, rc.right, rc.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, old_surface);
    DeleteObject(surface);
    DeleteDC(dc);
}

// Keys typed in the search field that drive the cards. True when the key was used.
bool ClipPicker::SearchKey(WPARAM key)
{
    bool ctrl = GetKeyState(VK_CONTROL) < 0;
    int page = std::max(1, static_cast<int>(strip_.right - strip_.left) / (card_width_ + card_gap_));
    switch (key) {
    case VK_LEFT:
    case VK_RIGHT:
        if (ctrl)
            SetChip(chip_ + (key == VK_LEFT ? -1 : 1));
        else
            MoveSelection(key == VK_LEFT ? -1 : 1);
        return true;
    case VK_UP: MoveSelection(-1); return true;
    case VK_DOWN: MoveSelection(1); return true;
    case VK_PRIOR: MoveSelection(-page); return true;
    case VK_NEXT: MoveSelection(page); return true;
    case VK_HOME:
    case VK_END:
        if (!ctrl)
            return false;   // plain Home / End move the caret in the search text
        Select(key == VK_HOME ? 0 : (shown_.empty() ? 0 : shown_.size() - 1));
        return true;
    case VK_RETURN: Pick(true); return true;
    case VK_ESCAPE:
        if (GetWindowTextLengthW(search_) > 0 || chip_ != 0) {
            chip_ = 0;
            scroll_ = 0;
            SetWindowTextW(search_, L"");   // EN_CHANGE filters again
            Filter(0, 0);
        } else {
            Close();
        }
        return true;
    case VK_DELETE:
        if (!ctrl && GetWindowTextLengthW(search_) > 0)
            return false;   // edits the search text
        DeleteSelected();
        return true;
    case 'C': {
        DWORD from = 0, to = 0;
        SendMessageW(search_, EM_GETSEL, reinterpret_cast<WPARAM>(&from), reinterpret_cast<LPARAM>(&to));
        if (!ctrl || from != to)
            return false;   // copies the selected search text
        Pick(false);
        return true;
    }
    case 'P':
        if (!ctrl)
            return false;
        TogglePin();
        return true;
    case 'N':
        if (!ctrl)
            return false;
        BeginNote();
        return true;
    case 'A':
        if (!ctrl)
            return false;
        SendMessageW(search_, EM_SETSEL, 0, -1);
        return true;
    default:
        return false;
    }
}

LRESULT CALLBACK ClipPicker::SearchProc(HWND edit, UINT message, WPARAM wparam, LPARAM lparam)
{
    auto *self = reinterpret_cast<ClipPicker *>(GetWindowLongPtrW(edit, GWLP_USERDATA));
    WNDPROC original = self->search_proc_;
    if (message == WM_KEYDOWN && self->window_ && self->SearchKey(wparam))
        return 0;   // the picker may be closed by now
    if (message == WM_CHAR) {
        // Control characters would beep or type a box; the clipboard and undo keys stay with the field.
        bool editing = wparam == 0x08 || wparam == 0x03 || wparam == 0x16 || wparam == 0x18 || wparam == 0x1a;
        if ((wparam < 0x20 && !editing) || wparam == 0x7f)
            return 0;
    }
    if (message == WM_PAINT && self->window_ && GetWindowTextLengthW(edit) == 0) {
        LRESULT result = CallWindowProcW(original, edit, message, wparam, lparam);
        HDC dc = GetDC(edit);
        RECT rc;
        GetClientRect(edit, &rc);
        SetBkMode(dc, TRANSPARENT);
        DrawLine(dc, self->placeholder_, rc, self->font_, kDim, DT_LEFT);
        ReleaseDC(edit, dc);
        return result;
    }
    return CallWindowProcW(original, edit, message, wparam, lparam);
}

LRESULT CALLBACK ClipPicker::NoteProc(HWND edit, UINT message, WPARAM wparam, LPARAM lparam)
{
    auto *self = reinterpret_cast<ClipPicker *>(GetWindowLongPtrW(edit, GWLP_USERDATA));
    WNDPROC original = self->note_proc_;
    if (message == WM_KEYDOWN && (wparam == VK_RETURN || wparam == VK_ESCAPE)) {
        self->EndNote(wparam == VK_RETURN);
        return 0;
    }
    if (message == WM_KEYDOWN && wparam == 'A' && GetKeyState(VK_CONTROL) < 0) {
        SendMessageW(edit, EM_SETSEL, 0, -1);
        return 0;
    }
    if (message == WM_CHAR) {
        bool editing = wparam == 0x08 || wparam == 0x03 || wparam == 0x16 || wparam == 0x18 || wparam == 0x1a;
        if ((wparam < 0x20 && !editing) || wparam == 0x7f)
            return 0;
    }
    return CallWindowProcW(original, edit, message, wparam, lparam);
}

LRESULT CALLBACK ClipPicker::WindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    auto *self = reinterpret_cast<ClipPicker *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        self = static_cast<ClipPicker *>(reinterpret_cast<CREATESTRUCTW *>(lparam)->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        return DefWindowProcW(window, message, wparam, lparam);
    }
    if (!self || self->window_ != window)
        return DefWindowProcW(window, message, wparam, lparam);   // being created or going away

    switch (message) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(window, &ps);
        self->Paint(dc);
        EndPaint(window, &ps);
        return 0;
    }
    case WM_CTLCOLOREDIT: {
        HDC dc = reinterpret_cast<HDC>(wparam);
        SetTextColor(dc, kText);
        SetBkColor(dc, kField);
        return reinterpret_cast<LRESULT>(self->edit_brush_);
    }
    case WM_COMMAND:
        if (reinterpret_cast<HWND>(lparam) == self->search_ && HIWORD(wparam) == EN_CHANGE) {
            self->scroll_ = 0;
            self->hint_id_ = 0;
            self->Filter(0, 0);
        }
        return 0;
    case WM_SETFOCUS:
        SetFocus(self->note_ ? self->note_ : self->search_);
        return 0;
    case WM_LBUTTONDOWN: {
        POINT pt = { static_cast<short>(LOWORD(lparam)), static_cast<short>(HIWORD(lparam)) };
        if (self->note_) {
            self->EndNote(true);
            return 0;
        }
        int chip = self->HitChip(pt);
        int card = self->HitCard(pt);
        if (chip >= 0) {
            self->SetChip(chip);
        } else if (card >= 0) {
            self->Select(static_cast<size_t>(card));
            self->Pick(true);   // a click on a card pastes it
        }
        return 0;
    }
    case WM_RBUTTONUP: {
        POINT pt = { static_cast<short>(LOWORD(lparam)), static_cast<short>(HIWORD(lparam)) };
        if (self->note_)
            self->EndNote(true);
        int card = self->window_ ? self->HitCard(pt) : -1;
        if (card >= 0) {
            self->Select(static_cast<size_t>(card));
            ClientToScreen(window, &pt);
            self->ShowMenu(pt);
        }
        return 0;
    }
    case WM_MOUSEWHEEL: {
        if (self->note_)
            return 0;
        int delta = static_cast<short>(HIWORD(wparam));
        self->scroll_ -= delta * (self->card_width_ + self->card_gap_) / WHEEL_DELTA;
        self->ClampScroll();
        InvalidateRect(window, nullptr, FALSE);
        return 0;
    }
    case WM_ACTIVATE:
        if (LOWORD(wparam) == WA_INACTIVE)
            self->Close();
        return 0;
    case WM_CLOSE:
        self->Close();
        return 0;
    default:
        break;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

}
