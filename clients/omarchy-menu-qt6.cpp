#include "omarchy-menu-qt6.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusMetaType>
#include <QDBusServiceWatcher>
#include <QEvent>
#include <QMenu>
#include <QPointer>
#include <QTimer>
#include <QWindow>
#include <private/qdesktopunixservices_p.h>
#include <private/qguiapplication_p.h>
#include <qpa/qplatformintegration.h>

namespace Omarchy {
namespace {
constexpr auto Name = "org.omarchy.Titlebars";
constexpr auto Path = "/org/omarchy/Titlebars";
constexpr auto Interface = "org.omarchy.Titlebars.AppMenu1";
using Item = std::tuple<int, QString, bool>;
using Items = QList<Item>;

QString plainLabel(const QString &text) {
  QString label;
  for (int i = 0; i < text.size(); ++i) {
    if (text[i] == '&' && (i + 1 == text.size() || text[i + 1] != '&'))
      continue;
    if (text[i] == '&')
      ++i;
    label += text[i];
  }
  return label;
}

// Isolate Qt's private API here. Use Qt's own xdg-foreign export, just as
// when identifying the parent window of a file chooser on Wayland.
QString exportedHandle(QWidget *window) {
  if (!window->windowHandle() || !QGuiApplication::platformName().startsWith("wayland"))
    return {};
  auto services = dynamic_cast<QDesktopUnixServices *>(QGuiApplicationPrivate::platformIntegration()->services());
  if (!services)
    return {};
  auto identifier = services->portalWindowIdentifier(window->windowHandle());
  return identifier.startsWith("wayland:") ? identifier.mid(8) : QString{};
}

class Menu : public QObject {
  Q_OBJECT
public:
  explicit Menu(QMenuBar *bar) : QObject(bar), bar(bar), window(bar->window()) {
    qDBusRegisterMetaType<Item>();
    qDBusRegisterMetaType<Items>();
    auto bus = QDBusConnection::sessionBus();
    bus.connect(Name, Path, Interface, "Activate", this, SLOT(activate(QString,int,int,int)));
    bus.connect(Name, Path, Interface, "Presented", this, SLOT(presented(QString,bool)));
    auto watcher = new QDBusServiceWatcher(Name, bus, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceUnregistered, this, [this] { presented(handle, false); });
    connect(watcher, &QDBusServiceWatcher::serviceRegistered, this, &Menu::schedule);
    bar->installEventFilter(this);
    window->installEventFilter(this);
    schedule();
  }

  ~Menu() override {
    if (!handle.isEmpty())
      send({});
  }

private:
  void send(const Items &items) {
    auto call = QDBusMessage::createMethodCall(Name, Path, Interface, "SetMenu");
    call.setAutoStartService(false);
    call << handle << QVariant::fromValue(items);
    QDBusConnection::sessionBus().asyncCall(call, 2000);
  }

  void clear() {
    if (!handle.isEmpty())
      send({});
    presented(handle, false);
    handle.clear();
    actions.clear();
  }

  void schedule() {
    if (pending)
      return;
    pending = true;
    QTimer::singleShot(0, this, [this] {
      pending = false;
      if (!window || !window->isVisible())
        return;
      if (handle.isEmpty())
        handle = exportedHandle(window);
      if (handle.isEmpty())
        return;
      Items items;
      actions.clear();
      // Keep stale activations from reaching a different action after edits.
      firstId = firstId > INT_MAX - 128 ? 0 : firstId + 64;
      for (auto action : bar->actions()) {
        if (!action->isVisible() || action->isSeparator())
          continue;
        const auto label = plainLabel(action->text());
        if (label.isEmpty())
          continue;
        if (items.size() == 64 || label.contains('\n') || label.contains('\r') || label.contains('\t')) {
          items.clear();
          actions.clear();
          break;
        }
        items.emplaceBack(firstId + int(actions.size()), label, action->isEnabled());
        actions.append(action);
      }
      send(items);
    });
  }

  bool eventFilter(QObject *object, QEvent *event) override {
    if (object == window && event->type() == QEvent::Hide)
      clear();
    if ((object == window && event->type() == QEvent::Show) ||
        (object == bar && (event->type() == QEvent::ActionChanged || event->type() == QEvent::ActionAdded ||
                           event->type() == QEvent::ActionRemoved)))
      schedule();
    return false;
  }

private slots:
  void presented(const QString &target, bool complete) {
    if (handle.isEmpty() || handle != target || collapsed == complete)
      return;
    // Keep the widget visible to Qt so its Alt mnemonics remain registered.
    collapsed = complete;
    if (complete) {
      minHeight = bar->minimumHeight();
      maxHeight = bar->maximumHeight();
      bar->setFixedHeight(0);
    } else {
      bar->setMaximumHeight(maxHeight);
      bar->setMinimumHeight(minHeight);
    }
  }

  void activate(const QString &target, int id, int x, int y) {
    if (!window || target != handle || id < firstId)
      return;
    auto action = actions.value(id - firstId);
    if (!action || !action->isVisible() || !action->isEnabled() || !bar->actions().contains(action))
      return;
    if (popup && popup->isVisible()) {
      // aboutToHide handlers may rebuild the menus or close this window.
      QPointer<Menu> self(this);
      popup->hide();
      if (!self || !window || !action || !bar->actions().contains(action))
        return;
    }
    if (!action->menu())
      return action->trigger();
    popup = action->menu();
    popup->popup(window->mapToGlobal(QPoint(x, y)));
  }

private:
  QMenuBar *bar;
  QPointer<QWidget> window;
  QPointer<QMenu> popup;
  QString handle;
  QList<QPointer<QAction>> actions;
  int firstId = 0;
  bool pending = false;
  bool collapsed = false;
  int minHeight = 0, maxHeight = 0;
};
} // namespace

void attachMenuBar(QMenuBar *bar) {
  // The app and the generic plugin can each carry a copy of this library.
  if (bar && !bar->property("_omarchy_menus_attached").toBool()) {
    bar->setProperty("_omarchy_menus_attached", true);
    new Menu(bar);
  }
}
} // namespace Omarchy

#include "omarchy-menu-qt6.moc"
