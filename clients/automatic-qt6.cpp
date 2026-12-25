#include "omarchy-menu-qt6.h"

#include <QEvent>
#include <QGenericPlugin>
#include <QGuiApplication>
#include <QMainWindow>
#include <QWindow>

// Qt loads generic plugins while constructing the application, before any
// widgets exist. Observe only the standard menu row of a top-level window.
class OmarchyMenuObserver final : public QObject {
public:
  OmarchyMenuObserver() { qGuiApp->installEventFilter(this); }

  bool eventFilter(QObject *object, QEvent *event) override {
    if (event->type() != QEvent::Show)
      return false;
    if (auto window = qobject_cast<QWindow *>(object)) {
      Omarchy::attachQuickMenuBar(window);
      return false;
    }
    auto bar = qobject_cast<QMenuBar *>(object);
    if (!bar || bar->isNativeMenuBar() || bar->cornerWidget(Qt::TopLeftCorner) || bar->cornerWidget(Qt::TopRightCorner))
      return false;
    auto window = qobject_cast<QMainWindow *>(bar->window());
    if (window && window->menuWidget() == bar)
      Omarchy::attachMenuBar(bar);
    return false;
  }
};

class OmarchyMenuPlugin final : public QGenericPlugin {
  Q_OBJECT
  Q_PLUGIN_METADATA(IID QGenericPluginFactoryInterface_iid FILE "automatic-qt6.json")
public:
  QObject *create(const QString &key, const QString &) override {
    if (key != "omarchy-menus")
      return nullptr;
    if (!QGuiApplication::platformName().startsWith("wayland") || qEnvironmentVariableIsSet("OMARCHY_MENUS_DISABLE") ||
        qVersion() != QLatin1String(QT_VERSION_STR))
      return new QObject; // A null result makes Qt report a plugin load failure.
    return new OmarchyMenuObserver;
  }
};

#include "automatic-qt6.moc"
