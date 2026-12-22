// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
// Renders the DMG window background (assets/dmg/background.tiff).
// Not part of the build: run by hand after changing the layout, then commit the output.
//
//   clang -fobjc-arc -framework AppKit assets/dmg/make_background.m -o build/make-dmg-background
//   build/make-dmg-background assets/dmg/background.png assets/dmg/background@2x.png
//   tiffutil -cathidpicheck assets/dmg/background.png assets/dmg/background@2x.png \
//            -out assets/dmg/background.tiff
//
// Per-product background (release.cmake uses assets/dmg/<module>/background.tiff when present):
//   build/make-dmg-background assets/dmg/pulse/background.png assets/dmg/pulse/background@2x.png \
//            Pulse "SYSTEM MONITOR"
//
// Geometry must match assets/dmg/DS_Store (window 660x460, 128 px icons centred at
// (170,200) and (490,200)).
#import <AppKit/AppKit.h>

static const CGFloat kWidth = 660, kHeight = 460;
static const CGFloat kIconY = 200, kLeftX = 170, kRightX = 490;

// Title "TMT <product>" and tagline; the defaults are the all-in-one background.
static NSString *gProduct = @"Utilities", *gTagline = @"PULSE · CLIP · SNAP";

static NSColor *rgb(int r, int g, int b, CGFloat a) {
  return [NSColor colorWithSRGBRed:r / 255.0 green:g / 255.0 blue:b / 255.0 alpha:a];
}

// System font in another design (rounded / serif / monospaced) at the given weight.
static NSFont *designFont(NSFontDescriptorSystemDesign design, CGFloat size, NSFontWeight weight) {
  NSFont *base = [NSFont systemFontOfSize:size weight:weight];
  NSFontDescriptor *d = [base.fontDescriptor fontDescriptorWithDesign:design];
  return (d ? [NSFont fontWithDescriptor:d size:size] : nil) ?: base;
}

static NSDictionary *style(NSFont *font, NSColor *color, CGFloat kern) {
  NSMutableParagraphStyle *para = [NSMutableParagraphStyle new];
  para.alignment = NSTextAlignmentCenter;
  return @{NSFontAttributeName: font, NSForegroundColorAttributeName: color,
           NSParagraphStyleAttributeName: para, NSKernAttributeName: @(kern)};
}

static void drawLine(NSAttributedString *text, CGFloat y, CGFloat height) {
  [text drawInRect:NSMakeRect(0, y, kWidth, height)];
}

static void drawBackground(void) {
  // Soft light base with a brand-blue glow behind each icon slot.
  NSGradient *base = [[NSGradient alloc] initWithStartingColor:rgb(248, 251, 255, 1)
                                                   endingColor:rgb(229, 238, 250, 1)];
  [base drawInRect:NSMakeRect(0, 0, kWidth, kHeight) angle:90];
  NSGradient *glow = [[NSGradient alloc] initWithStartingColor:rgb(56, 170, 255, 0.16)
                                                   endingColor:rgb(56, 170, 255, 0)];
  for (NSNumber *x in @[@(kLeftX), @(kRightX)]) {
    NSPoint c = NSMakePoint(x.doubleValue, kIconY);
    [glow drawFromCenter:c radius:0 toCenter:c radius:120 options:0];
  }

  NSColor *ink = rgb(14, 34, 72, 1), *brand = rgb(40, 140, 245, 1), *muted = rgb(90, 110, 145, 1);

  // Title: rounded heavy, "Utilities" in brand blue.
  NSFont *titleFont = designFont(NSFontDescriptorSystemDesignRounded, 34, NSFontWeightHeavy);
  NSMutableAttributedString *title =
      [[NSMutableAttributedString alloc] initWithString:@"TMT " attributes:style(titleFont, ink, -0.3)];
  [title appendAttributedString:[[NSAttributedString alloc] initWithString:gProduct
                                                                attributes:style(titleFont, brand, -0.3)]];
  drawLine(title, 26, 48);

  // Tagline: tracked capitals, kept narrower than the title.
  drawLine([[NSAttributedString alloc]
               initWithString:gTagline
                   attributes:style([NSFont systemFontOfSize:12 weight:NSFontWeightSemibold], muted, 1.6)],
           74, 18);

  // Arrow from the app slot to the Applications slot: dashed shaft + solid head.
  CGFloat x0 = kLeftX + 92, x1 = kRightX - 92;
  NSBezierPath *shaft = [NSBezierPath bezierPath];
  [shaft moveToPoint:NSMakePoint(x0, kIconY)];
  [shaft lineToPoint:NSMakePoint(x1 - 16, kIconY)];
  shaft.lineWidth = 5;
  shaft.lineCapStyle = NSLineCapStyleRound;
  CGFloat dash[] = {1, 12};
  [shaft setLineDash:dash count:2 phase:0];
  [rgb(40, 140, 245, 1) setStroke];
  [shaft stroke];

  NSBezierPath *head = [NSBezierPath bezierPath];
  [head moveToPoint:NSMakePoint(x1, kIconY)];
  [head lineToPoint:NSMakePoint(x1 - 22, kIconY - 14)];
  [head lineToPoint:NSMakePoint(x1 - 22, kIconY + 14)];
  [head closePath];
  [rgb(40, 140, 245, 1) setFill];
  [head fill];

  // Quick guide. A DMG background cannot follow the system language, so it uses
  // English, the default/fallback UI language.
  drawLine([[NSAttributedString alloc]
               initWithString:@"Drag the app into Applications to install"
                   attributes:style(designFont(NSFontDescriptorSystemDesignSerif, 17, NSFontWeightMedium),
                                    ink, 0)],
           314, 26);

  // Divider + first-launch hint (the app is not notarized).
  NSBezierPath *line = [NSBezierPath bezierPath];
  [line moveToPoint:NSMakePoint(250, 354)];
  [line lineToPoint:NSMakePoint(kWidth - 250, 354)];
  line.lineWidth = 1;
  [rgb(14, 34, 72, 0.12) setStroke];
  [line stroke];
  NSFont *hintFont = [NSFont systemFontOfSize:12 weight:NSFontWeightRegular];
  NSMutableAttributedString *hint = [[NSMutableAttributedString alloc]
      initWithString:@"First launch: right-click the app, then choose " attributes:style(hintFont, muted, 0)];
  [hint appendAttributedString:[[NSAttributedString alloc]
      initWithString:@"Open"
          attributes:style(designFont(NSFontDescriptorSystemDesignMonospaced, 12, NSFontWeightSemibold),
                           brand, 0)]];
  drawLine(hint, 366, 18);

  drawLine([[NSAttributedString alloc]
               initWithString:@"© 2026 TMT Electronic"
                   attributes:style([NSFont systemFontOfSize:10 weight:NSFontWeightMedium],
                                    rgb(90, 110, 145, 0.7), 0.6)],
           402, 16);
}

static BOOL render(NSString *path, CGFloat scale) {
  NSBitmapImageRep *rep = [[NSBitmapImageRep alloc]
      initWithBitmapDataPlanes:NULL pixelsWide:(NSInteger)(kWidth * scale)
                    pixelsHigh:(NSInteger)(kHeight * scale) bitsPerSample:8 samplesPerPixel:4
                      hasAlpha:YES isPlanar:NO colorSpaceName:NSCalibratedRGBColorSpace
                   bytesPerRow:0 bitsPerPixel:0];
  rep.size = NSMakeSize(kWidth, kHeight);   // points; pixel count carries the scale
  NSGraphicsContext *ctx = [NSGraphicsContext graphicsContextWithBitmapImageRep:rep];
  ctx = [NSGraphicsContext graphicsContextWithCGContext:ctx.CGContext flipped:YES];
  CGContextTranslateCTM(ctx.CGContext, 0, kHeight);
  CGContextScaleCTM(ctx.CGContext, 1, -1);  // top-left origin, like Finder coordinates
  [NSGraphicsContext saveGraphicsState];
  NSGraphicsContext.currentContext = ctx;
  drawBackground();
  [NSGraphicsContext restoreGraphicsState];
  NSData *png = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
  return [png writeToFile:path atomically:YES];
}

int main(int argc, const char *argv[]) {
  @autoreleasepool {
    if (argc != 3 && argc != 5) {
      fprintf(stderr, "usage: %s <out@1x.png> <out@2x.png> [<product> <tagline>]\n", argv[0]);
      return 2;
    }
    if (argc == 5) {
      gProduct = @(argv[3]);
      gTagline = @(argv[4]);
    }
    BOOL ok = render(@(argv[1]), 1) && render(@(argv[2]), 2);
    return ok ? 0 : 1;
  }
}
