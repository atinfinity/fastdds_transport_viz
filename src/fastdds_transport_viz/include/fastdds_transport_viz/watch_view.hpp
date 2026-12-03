// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// The view of --watch on a terminal (#282): keys, the part of the table in sight, the lines
// of a frame. Pure functions; the terminal itself is in main.cpp.

#ifndef FASTDDS_TRANSPORT_VIZ__WATCH_VIEW_HPP_
#define FASTDDS_TRANSPORT_VIZ__WATCH_VIEW_HPP_

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "fastdds_transport_viz/render.hpp"
#include "fastdds_transport_viz/row_sort.hpp"

namespace fastdds_transport_viz
{

enum class Key
{
  None,    // nothing
  Other,   // a key without a meaning here
  Char,    // KeyEvent::ch
  Escape,  // ESC and no sequence: nothing followed it in time, or a key of its own did
  Up,
  Down,
  PageUp,
  PageDown,
  Home,
  End
};

struct KeyEvent
{
  Key key{Key::None};
  char ch{0};
};

/// The first key of `buf`; `consumed` is how many of its bytes that took. An escape sequence
/// without a meaning is swallowed as a whole (Other), so that its letters are no keys. None and
/// 0 bytes: the buffer is empty or ends inside a sequence (a lone ESC too), read on; the
/// caller takes a lone ESC that nothing followed in time as Escape. An ESC before a byte that
/// starts no sequence is Escape, and that byte the next key (#366): Esc and a key typed at
/// once, which is also what a terminal sends for Alt and a key.
KeyEvent parse_key(const std::string & buf, size_t & consumed);

/// What is in sight: `top` is the first visible line of the rows followed by the legend. From
/// frame to frame the topic counts, not the line number: `anchor_key` and the line inside the
/// topic's block, or no key and the line inside the legend.
struct Viewport
{
  std::string anchor_key;
  size_t offset{0};
  size_t top{0};
  bool help{false};
  bool matrix{false};   // --matrix: the help lists the keys it takes
};

/// Move the view by a scroll key (arrows or j k, Space PgDn, b PgUp, g Home, G End) on a
/// terminal of `rows` lines. False when the key is none of them.
bool scroll(Viewport & view, const KeyEvent & event, const TableParts & parts, size_t rows);

/// Find the place of the view in a new table or a terminal of another size. The first line
/// stays the first line; a topic that is gone leaves the line number as it was.
void reanchor(Viewport & view, const TableParts & parts, size_t rows);

/// The lines of one frame, at most `rows` (0 = no limit) and each cut to `cols` (0 = not cut).
/// What fits is the whole frame; otherwise the rows and the legend scroll between the fixed
/// title, column header and foot, and a line says where the view is.
std::vector<std::string> compose(
  const std::string & title, const TableParts & parts, const std::string & key_line,
  const Viewport & view, size_t rows, size_t cols);

/// What a key did to the line that `/` opens (#283).
enum class Edit
{
  Typing,
  Apply,    // Enter
  Cancel    // Esc
};

/// One key on the line of `/`: a printable byte is typed, Backspace takes the last character
/// back, Enter applies, Esc cancels; any other key does nothing.
Edit edit_line(std::string & text, const KeyEvent & event);

/// The key line while `/` is open: what is typed, and `error` when Enter found no regex in it.
/// Where that is wider than `cols` (0 = not cut), the end of what is typed and the cursor stay
/// in sight (#366): the hint goes, an error takes the place of the label, and the start of
/// the text is cut ("…").
std::string prompt_line(const std::string & text, const std::string & error, size_t cols = 0);

/// The key line of --watch (#366): what the keys of the view do. `/`, `w` and `s` (no `s`
/// under --matrix) are named where the line fits in `cols` (0 = not cut) with them; `?`
/// lists every key.
std::string key_line(bool paused, bool matrix, bool simple, size_t cols);

/// When --watch sorts its rows again (#283): every frame for name, transport and severity;
/// a measurement (latency, hz, loss, bytes) changes from frame to frame and would make rows
/// jump, so its order is taken on the first frame after the key was chosen, then every
/// WatchState::kHoldFrames frames, and held in between.
class SortHold
{
public:
  /// The key was chosen: the next frame sorts.
  void restart() {age_ = 0;}
  /// One frame: whether it sorts by `key` (true) or keeps the held order. A frame that a key
  /// `forced` between two of the interval does not count (#366): it sorts when a sort is due,
  /// and otherwise leaves the next one where it was.
  bool resort(const std::optional<SortKey> & key, bool forced = false);

private:
  int age_{0};
};

/// The bytes that paint a frame over the previous one.
std::string paint_sequence(const std::vector<std::string> & lines);

}  // namespace fastdds_transport_viz

#endif  // FASTDDS_TRANSPORT_VIZ__WATCH_VIEW_HPP_
