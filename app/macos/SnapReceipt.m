// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "SnapReceipt.h"

#import "tmt_product.h"

#include "snap_cli.h"
#include "snap_filename.h"
#include "snap_platform.h"

#include <stdio.h>
#include <time.h>

static const unsigned kMaxNameAttempts = 999;

NSString *SnapNewDesktopPath(void)
{
    NSString *desktop = NSSearchPathForDirectoriesInDomains(NSDesktopDirectory, NSUserDomainMask, YES).firstObject;
    if (!desktop)
        return nil;
    time_t now = time(NULL);
    struct tm local;
    localtime_r(&now, &local);
    const char *prefix = NSLocalizedString(@"snap.file.prefix", nil).UTF8String;
    const char *joiner = NSLocalizedString(@"snap.file.joiner", nil).UTF8String;
    char name[512];
    for (unsigned n = 1; n <= kMaxNameAttempts; n++) {
        if (snap_format_filename(&local, prefix, joiner, n, name, sizeof(name)) != 0)
            return nil;
        NSString *path = [desktop stringByAppendingPathComponent:@(name)];
        if (![NSFileManager.defaultManager fileExistsAtPath:path])
            return path;
    }
    return nil;
}

/// Frames input (owned by the caller), saves it to outPath (nil: the Desktop) and copies it when
/// asked. The saved path, or nil with *error set.
static NSString *frame_and_deliver(const SnapImage *input, double scale, NSString *outPath, BOOL copy,
                                   NSString **error)
{
    SnapImage *framed = snap_image_receipt(input);
    if (!framed) {
        if (error)
            *error = NSLocalizedString(@"snap.receipt.tooSmall", nil);
        return nil;
    }
    NSString *path = outPath ?: SnapNewDesktopPath();
    BOOL saved = path && snap_image_write_png(framed, path.fileSystemRepresentation, scale) == SNAP_OK;
    // The clipboard is replaced only for a picture that was saved: a failure leaves it as it was.
    BOOL copied = !saved || !copy || snap_image_copy_to_clipboard(framed, scale, NULL) == SNAP_OK;
    snap_image_release(framed);
    if (!saved) {
        if (error)
            *error = NSLocalizedString(@"snap.receipt.saveFailed", nil);
        return nil;
    }
    if (!copied) {
        if (error)
            *error = NSLocalizedString(@"snap.receipt.copyFailed", nil);
        return nil;
    }
    return path;
}

NSString *SnapReceiptFromClipboard(NSString **error)
{
    double scale = 1.0;
    SnapImage *input = snap_image_from_clipboard(&scale);
    if (!input) {
        if (error)
            *error = NSLocalizedString(@"snap.receipt.noImage", nil);
        return nil;
    }
    NSString *path = frame_and_deliver(input, scale, nil, YES, error);
    snap_image_release(input);
    return path;
}

static void print_line(FILE *stream, NSString *text)
{
    fprintf(stream, "%s\n", text.UTF8String);
}

static NSString *usage(void)
{
    return [NSString stringWithFormat:NSLocalizedString(@"snap.cli.usage", nil), @(TMT_URL_SCHEME)];
}

/// path made absolute against the current directory; nil when the bytes are no valid path.
static NSString *absolute_path(const char *path)
{
    NSString *p = [NSFileManager.defaultManager stringWithFileSystemRepresentation:path length:strlen(path)];
    if (!p.length)
        return nil;
    p = p.stringByExpandingTildeInPath;
    if (!p.isAbsolutePath)
        p = [NSFileManager.defaultManager.currentDirectoryPath stringByAppendingPathComponent:p];
    return p.stringByStandardizingPath;
}

int SnapReceiptHandleCommandLine(int argc, const char *const argv[])
{
    SnapCliOptions options;
    SnapCliCommand command = snap_cli_parse(argc, argv, &options);
    if (command == SNAP_CLI_NONE)
        return -1;
    if (command == SNAP_CLI_HELP) {
        print_line(stdout, usage());
        return SNAP_CLI_EXIT_OK;
    }
    if (command == SNAP_CLI_ERROR) {
        NSString *key = options.error == SNAP_CLI_ERR_MISSING_VALUE ? @"snap.cli.missingValue"
                      : options.error == SNAP_CLI_ERR_DUPLICATE ? @"snap.cli.duplicate" : @"snap.cli.unknownOption";
        print_line(stderr, [NSString stringWithFormat:NSLocalizedString(key, nil),
                                                      @(options.error_arg ? options.error_arg : "")]);
        print_line(stderr, usage());
        return SNAP_CLI_EXIT_USAGE;
    }
    @autoreleasepool {
        double scale = 1.0;
        NSString *in = options.in_path ? absolute_path(options.in_path) : nil;
        NSString *out = options.out_path ? absolute_path(options.out_path) : nil;
        if (options.out_path && !out) {
            print_line(stderr, NSLocalizedString(@"snap.receipt.saveFailed", nil));
            return SNAP_CLI_EXIT_FAILED;
        }
        SnapImage *input = options.in_path ? (in ? snap_image_read(in.fileSystemRepresentation, &scale) : NULL)
                                           : snap_image_from_clipboard(&scale);
        if (!input) {
            print_line(stderr, NSLocalizedString(options.in_path ? @"snap.receipt.readFailed" : @"snap.receipt.noImage", nil));
            return SNAP_CLI_EXIT_FAILED;
        }
        NSString *error = nil;
        NSString *path = frame_and_deliver(input, scale, out, options.copy != 0, &error);
        snap_image_release(input);
        if (!path) {
            print_line(stderr, error ?: NSLocalizedString(@"snap.receipt.saveFailed", nil));
            return SNAP_CLI_EXIT_FAILED;
        }
        print_line(stdout, path);
        return SNAP_CLI_EXIT_OK;
    }
}
