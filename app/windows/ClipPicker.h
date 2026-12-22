// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <windows.h>

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

extern "C" {
#include "clip_types.h"
}

namespace tmt {

// One history entry as the picker shows it. `folded` is the clip_search_fold text the filter matches.
struct ClipPickerRow {
    uint64_t id = 0;
    ClipKind kind = CLIP_KIND_TEXT;
    bool pinned = false;
    bool code = false;        // text that looks like source code: drawn in a fixed-pitch font
    std::wstring text;        // preview: the text, the URL, or file names one per line
    std::wstring note;
    std::wstring source;      // program the item was copied from, may be empty
    int64_t created = 0;
    uint32_t chars = 0;       // text and link: characters; file: number of files
    uint32_t lines = 0;
    uint32_t width = 0;       // image: pixels
    uint32_t height = 0;
    uint64_t bytes = 0;
    std::string folded;
};

// What the picker asks of the history owner. Every call happens on the UI thread.
class ClipPickerDelegate {
public:
    virtual ~ClipPickerDelegate() = default;
    // The rows to show: pinned first, then newest first.
    virtual std::vector<ClipPickerRow> ClipRows() = 0;
    // Puts the item on the clipboard; with `paste` the picker has closed and the item goes
    // into the window that was in front before it opened.
    virtual void ClipPick(uint64_t id, bool paste) = 0;
    // False when the item is pinned (it stays).
    virtual bool ClipDelete(uint64_t id) = 0;
    virtual void ClipSetPinned(uint64_t id, bool pinned) = 0;
    // An empty note removes it. Returns the note as stored (trimmed, one line, capped).
    virtual std::wstring ClipSetNote(uint64_t id, const std::wstring &note) = 0;
    // A 32-bit premultiplied bitmap of an image item that fits max_width x max_height, or
    // nullptr. The caller owns it.
    virtual HBITMAP ClipThumbnail(uint64_t id, int max_width, int max_height, SIZE *size) = 0;
};

// A strip of cards along the bottom of the screen, like the macOS panel: a search field and kind
// filters over one row of cards. Arrows move, Enter pastes, Esc or losing focus closes.
class ClipPicker {
public:
    ~ClipPicker() { Close(); }
    bool Show(HWND owner, ClipPickerDelegate *delegate);
    void Close();
    bool IsOpen() const { return window_ != nullptr; }
    // The history changed underneath: reload the rows, keeping the selected item when it is still there.
    void Reload();

private:
    struct Thumb {
        HBITMAP bitmap = nullptr;
        SIZE size = {};
    };
    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    static LRESULT CALLBACK SearchProc(HWND edit, UINT message, WPARAM wparam, LPARAM lparam);
    static LRESULT CALLBACK NoteProc(HWND edit, UINT message, WPARAM wparam, LPARAM lparam);
    int Px(int dip) const { return MulDiv(dip, dpi_, 96); }
    void CreateFonts();
    void Layout();
    void Filter(uint64_t keep_id, size_t fallback_index);
    void Paint(HDC dc);
    void PaintCard(HDC dc, const RECT &card, const ClipPickerRow &row, bool selected);
    void PaintChips(HDC dc);
    RECT CardRect(size_t index) const;
    RECT NoteRect(const RECT &card) const;
    int HitCard(POINT pt) const;
    int HitChip(POINT pt) const;
    void Select(size_t index);
    void MoveSelection(int delta);
    void EnsureVisible();
    void ClampScroll();
    void SetChip(int chip);
    void SetHint(UINT string_id);
    const ClipPickerRow *Selected() const;
    void Pick(bool paste);
    void DeleteSelected();
    void TogglePin();
    void BeginNote();
    void EndNote(bool save);
    void ShowMenu(POINT screen);
    bool SearchKey(WPARAM key);
    const Thumb &ThumbFor(const ClipPickerRow &row, int max_width, int max_height);
    std::wstring AgeText(const ClipPickerRow &row) const;
    std::wstring DetailText(const ClipPickerRow &row) const;

    ClipPickerDelegate *delegate_ = nullptr;
    HWND window_ = nullptr;
    HWND search_ = nullptr;
    HWND note_ = nullptr;         // note editor, only while a note is being typed
    WNDPROC search_proc_ = nullptr;
    WNDPROC note_proc_ = nullptr;
    uint64_t note_id_ = 0;
    int dpi_ = 96;
    HFONT font_ = nullptr;
    HFONT font_bold_ = nullptr;
    HFONT font_small_ = nullptr;
    HFONT font_mono_ = nullptr;
    HBRUSH edit_brush_ = nullptr;
    RECT search_box_ = {};
    RECT chips_[5] = {};
    RECT strip_ = {};             // the row of cards
    RECT hint_rect_ = {};
    int card_width_ = 0;
    int card_gap_ = 0;
    int scroll_ = 0;              // pixels the strip is scrolled to the left
    int chip_ = 0;                // 0 = all, else index into the kind filters
    size_t selected_ = 0;         // index into shown_
    UINT hint_id_ = 0;            // 0 = the key hints
    std::wstring chip_text_[5];
    std::wstring placeholder_;
    std::vector<ClipPickerRow> rows_;
    std::vector<size_t> shown_;   // indexes into rows_ for the cards shown
    std::unordered_map<uint64_t, Thumb> thumbs_;
};

}
