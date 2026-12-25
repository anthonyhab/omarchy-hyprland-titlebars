#include "omarchy-menu-qt6.h"

#include <algorithm>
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
QString exportedHandle(QWindow *window) {
  if (!window || !QGuiApplication::platformName().startsWith("wayland"))
    return {};
  auto services = dynamic_cast<QDesktopUnixServices *>(QGuiApplicationPrivate::platformIntegration()->services());
  if (!services)
    return {};
  auto identifier = services->portalWindowIdentifier(window);
  return identifier.startsWith("wayland:") ? identifier.mid(8) : QString{};
}

class Menu : public QObject {
  Q_OBJECT
public:
  Menu(QObject *bar, QObject *window) : QObject(bar), window(window) {
    qDBusRegisterMetaType<Item>();
    qDBusRegisterMetaType<Items>();
    auto bus = QDBusConnection::sessionBus();
    bus.connect(Name, Path, Interface, "Activate", this, SLOT(activate(QString,int,int,int)));
    bus.connect(Name, Path, Interface, "Presented", this, SLOT(presented(QString,bool)));
    auto watcher = new QDBusServiceWatcher(Name, bus, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceUnregistered, this, [this] { presented(handle, false); });
    connect(watcher, &QDBusServiceWatcher::serviceRegistered, this, &Menu::schedule);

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

protected slots:
  void schedule() {
    if (pending)
      return;
    pending = true;
    QTimer::singleShot(0, this, [this] {
      pending = false;
      if (!window || !window->property("visible").toBool())
        return;
      actions.clear();
      firstId = firstId > INT_MAX - 128 ? 0 : firstId + 64;
      Items items;
      collect(items);
      if (items.size() > 64 || std::any_of(items.begin(), items.end(), [](const auto &item) {
            const auto &text = std::get<1>(item);
            return text.isEmpty() || text.contains('\n') || text.contains('\r') || text.contains('\t');
          })) {
        actions.clear();
        items.clear();
      }
      // An ApplicationWindow may never have a menubar (e.g. Folio).
      // Leave its surface alone until there is something to publish.
      if (handle.isEmpty() && !items.empty())
        handle = exportedHandle(surface());
      if (!handle.isEmpty())
        send(items);
    });
  }

protected:
  void add(Items &items, QObject *action, const QString &text, bool enabled) {
    items.emplaceBack(firstId + int(actions.size()), plainLabel(text), enabled);
    actions.append(action);
  }

  bool eventFilter(QObject *object, QEvent *event) override {
    if (object == window && event->type() == QEvent::Hide)
      clear();
    if (object == window && event->type() == QEvent::Show)
      schedule();
    return false;
  }

  virtual QWindow *surface() = 0;
  virtual void collect(Items &) = 0;
  virtual void collapse(bool) = 0;
  virtual void open(QObject *, int, int) = 0;
  QPointer<QObject> window;
  bool collapsed = false;

private slots:
  void presented(const QString &target, bool complete) {
    if (handle.isEmpty() || handle != target || collapsed == complete)
      return;
    collapsed = complete;
    collapse(complete);
  }

  void activate(const QString &target, int id, int x, int y) {
    if (!window || !collapsed || target != handle || id < firstId)
      return;
    if (auto action = actions.value(id - firstId))
      open(action, x, y);
  }

private:
  QString handle;
  QList<QPointer<QObject>> actions;
  int firstId = 0;
  bool pending = false;
};

class WidgetMenu : public Menu {
public:
  explicit WidgetMenu(QMenuBar *bar) : Menu(bar, bar->window()), bar(bar) {
    bar->installEventFilter(this);
  }

private:
  QWindow *surface() override { return bar->window()->windowHandle(); }

  bool eventFilter(QObject *object, QEvent *event) override {
    if (object == bar && (event->type() == QEvent::ActionChanged || event->type() == QEvent::ActionAdded ||
                          event->type() == QEvent::ActionRemoved))
      schedule();
    return Menu::eventFilter(object, event);
  }

  void collect(Items &items) override {
    for (auto action : bar->actions())
      if (action->isVisible() && !action->isSeparator() && !plainLabel(action->text()).isEmpty())
        add(items, action, action->text(), action->isEnabled());
  }

  void collapse(bool complete) override {
    // Keep the widget visible to Qt so its Alt mnemonics remain registered.
    if (complete) {
      minHeight = bar->minimumHeight();
      maxHeight = bar->maximumHeight();
      bar->setFixedHeight(0);
    } else {
      bar->setMaximumHeight(maxHeight);
      bar->setMinimumHeight(minHeight);
    }
  }

  void open(QObject *object, int x, int y) override {
    QPointer<QAction> action = qobject_cast<QAction *>(object);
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
    popup->popup(bar->window()->mapToGlobal(QPoint(x, y)));
  }

  QMenuBar *bar;
  QPointer<QMenu> popup;
  int minHeight = 0, maxHeight = 0;
};

// Use the public QML properties and invokables without linking Qt Quick
// into every Qt Widgets process. The application still owns each Menu.
class QuickMenu : public Menu {
public:
  explicit QuickMenu(QWindow *window) : Menu(window, window), view(window) {
    connect(window, SIGNAL(menuBarChanged()), this, SLOT(schedule()));
  }

private:
  QWindow *surface() override { return view; }

  void collect(Items &items) override {
    auto current = window->property("menuBar").value<QObject *>();
    if (bar != current) {
      if (bar) {
        disconnect(bar, nullptr, this, nullptr);
        if (collapsed)
          collapse(false);
      }
      bar = current && current->inherits("QQuickMenuBar") ? current : nullptr;
      if (bar) {
        connect(bar, SIGNAL(menusChanged()), this, SLOT(schedule()));
        connect(bar, SIGNAL(visibleChanged()), this, SLOT(schedule()));
        if (collapsed)
          collapse(true);
      }
    }
    for (auto connection : changes)
      disconnect(connection);
    changes.clear();
    if (!bar || !bar->property("visible").toBool())
      return;
    int count = bar->property("count").toInt();
    if (count > 64)
      return;
    for (int i = 0; i < count; ++i) {
      QObject *item = nullptr;
      if (!QMetaObject::invokeMethod(bar, "itemAt", QGenericReturnArgument("QQuickItem*", &item), QGenericArgument("int", &i)) ||
          !item || !item->inherits("QQuickMenuBarItem")) {
        items.clear();
        return;
      }
      changes << connect(item, SIGNAL(textChanged()), this, SLOT(schedule()))
              << connect(item, SIGNAL(enabledChanged()), this, SLOT(schedule()))
              << connect(item, SIGNAL(visibleChanged()), this, SLOT(schedule()));
      if (item->property("visible").toBool())
        add(items, item, item->property("text").toString(), item->property("enabled").toBool());
    }
  }

  void collapse(bool complete) override {
    if (!bar)
      return;
    if (complete) {
      height = bar->property("height");
      clip = bar->property("clip");
      bar->setProperty("clip", true);
      bar->setProperty("height", 0);
    } else {
      bar->setProperty("height", height);
      bar->setProperty("clip", clip);
    }
  }

  void open(QObject *item, int x, int y) override {
    if (!bar || item->property("menuBar").value<QObject *>() != bar || !item->property("enabled").toBool() ||
        !item->property("visible").toBool())
      return;
    QPointer<QObject> menu = item->property("menu").value<QObject *>();
    if (!menu)
      return;
    QPointer<QuickMenu> self(this);
    if (popup && popup->property("visible").toBool())
      QMetaObject::invokeMethod(popup, "close");
    if (!self || !menu)
      return;
    popup = menu;
    auto parent = menu->property("parent").value<QObject *>();
    QPointF position;
    if (parent && QMetaObject::invokeMethod(parent, "mapFromGlobal", qReturnArg(position), view->mapToGlobal(QPointF(x, y))))
      QMetaObject::invokeMethod(menu, "popup", position);
  }

  QPointer<QObject> popup;
  QWindow *view;
  QPointer<QObject> bar;
  QVariant height, clip;
  QList<QMetaObject::Connection> changes;
};
} // namespace

void attachMenuBar(QMenuBar *bar) {
  // The app and the generic plugin can each carry a copy of this library.
  if (bar && !bar->property("_omarchy_menus_attached").toBool()) {
    bar->setProperty("_omarchy_menus_attached", true);
    new WidgetMenu(bar);
  }
}

void attachQuickMenuBar(QWindow *window) {
  if (window && window->inherits("QQuickApplicationWindow") && !window->property("_omarchy_menus_attached").toBool()) {
    window->setProperty("_omarchy_menus_attached", true);
    new QuickMenu(window);
  }
}
} // namespace Omarchy

#include "omarchy-menu-qt6.moc"
