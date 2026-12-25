#pragma once
#include <QMenuBar>

namespace Omarchy {
// Attach once. The adapter follows the bar's lifetime and its top-level actions.
void attachMenuBar(QMenuBar *bar);
void attachQuickMenuBar(QWindow *window);
}
