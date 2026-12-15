#include "SplitAlgorithms.h"

#include <algorithm>
#include <cstdlib>
#include <utility>

namespace qhostty {

int directionalNeighbor(const QList<QRect>& panes,
                        int current,
                        ghostty_action_goto_split_e direction) {
  if (current < 0 || current >= panes.size()) {
    return -1;
  }

  const bool horizontal = direction == GHOSTTY_GOTO_SPLIT_LEFT ||
                          direction == GHOSTTY_GOTO_SPLIT_RIGHT;
  const QRect& source = panes.at(current);
  int best = -1;
  std::pair<int, int> bestScore;
  for (int index = 0; index < panes.size(); ++index) {
    const QRect& target = panes.at(index);
    // A neighbor must overlap the source along the shared edge.
    const bool overlaps =
        horizontal ? target.bottom() >= source.top() && target.top() <= source.bottom()
                   : target.right() >= source.left() && target.left() <= source.right();
    if (!overlaps) {
      continue;
    }

    int gap;
    switch (direction) {
      case GHOSTTY_GOTO_SPLIT_LEFT:
        gap = source.left() - target.right();
        break;
      case GHOSTTY_GOTO_SPLIT_RIGHT:
        gap = target.left() - source.right();
        break;
      case GHOSTTY_GOTO_SPLIT_UP:
        gap = source.top() - target.bottom();
        break;
      case GHOSTTY_GOTO_SPLIT_DOWN:
        gap = target.top() - source.bottom();
        break;
      default:
        return -1;
    }
    if (gap <= 0) {
      continue;
    }

    const QPoint offset = target.center() - source.center();
    const int distance = std::abs(horizontal ? offset.y() : offset.x());
    const auto score = std::pair{gap, distance};
    if (best < 0 || score < bestScore) {
      bestScore = score;
      best = index;
    }
  }
  return best;
}

bool resizeAdjacent(QList<int>& sizes, int index, bool positive, int amount) {
  if (index < 0 || index >= sizes.size() || amount <= 0) {
    return false;
  }

  int neighbor = -1;
  int activeDelta = 0;
  if (positive && index + 1 < sizes.size()) {
    neighbor = index + 1;
    activeDelta = amount;
  } else if (positive && index > 0) {
    neighbor = index - 1;
    activeDelta = -amount;
  } else if (!positive && index > 0) {
    neighbor = index - 1;
    activeDelta = amount;
  } else if (!positive && index + 1 < sizes.size()) {
    neighbor = index + 1;
    activeDelta = -amount;
  } else {
    return false;
  }

  const int donor = activeDelta > 0 ? neighbor : index;
  const int appliedAmount = std::min(amount, sizes.at(donor) - 1);
  if (appliedAmount <= 0) {
    return false;
  }
  const int applied = activeDelta > 0 ? appliedAmount : -appliedAmount;
  sizes[index] += applied;
  sizes[neighbor] -= applied;
  return true;
}

}  // namespace qhostty
