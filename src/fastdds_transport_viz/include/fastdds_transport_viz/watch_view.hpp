// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// The view of --watch on a terminal (#282): keys, the part of the table in sight, the lines
// of a frame. Pure functions; the terminal itself is in main.cpp.

#ifndef FASTDDS_TRANSPORT_VIZ__WATCH_VIEW_HPP_
#define FASTDDS_TRANSPORT_VIZ__WATCH_VIEW_HPP_

#include <cstddef>
#include <string>
#include <vector>

#include "fastdds_transport_viz/render.hpp"

namespace fastdds_transport_viz
{

enum class Key
{
  None,    // nothing
  Other,   // a key without a meaning here
  Char,    // KeyEvent::ch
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
/// 0 bytes: the buffer is empty or ends inside a sequence (a lone ESC too), read on.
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

/// The bytes that paint a frame over the previous one.
std::string paint_sequence(const std::vector<std::string> & lines);

}  // namespace fastdds_transport_viz

#endif  // FASTDDS_TRANSPORT_VIZ__WATCH_VIEW_HPP_
