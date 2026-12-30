#ifndef _WIN32
#include <arm_acle.h>
#endif
#include "dock.h"
#ifdef DOCK_HAS_RESOURCES
#include "resources.hpp"
#endif
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtCore/QThread>
#include <QtGui/QCloseEvent>
#include <QtGui/QKeyEvent>
#include <QtGui/QPainter>
#include <QtWidgets/QApplication>
#include <QtWidgets/QDockWidget>
#include <QtWidgets/QMainWindow>
#include <utility>

// Minimal C declarations from OBS 32.0.4 obs-module.h, obs-frontend-api.h and util/base.h.
extern "C" {
struct obs_module;
bool obs_frontend_add_dock_by_id(const char *, const char *, void *);
void obs_frontend_remove_dock(const char *);
bool obs_frontend_add_custom_qdock(const char *, void *);
void *obs_frontend_get_main_window(void);
void blog(int, const char *, ...);
}

namespace {
constexpr int Info = 300, Error = 100;
enum Input : uint32_t { Move = 1, Down, Up, Wheel, Key, Text, Focus };

uint32_t modifiers(Qt::KeyboardModifiers m)
{
    // Cocoa Qt maps Command to ControlModifier and Control to MetaModifier.
    return (m.testFlag(Qt::ControlModifier) ? 1 : 0) |
           (m.testFlag(Qt::ShiftModifier) ? 2 : 0) |
           (m.testFlag(Qt::AltModifier) ? 4 : 0) |
           (m.testFlag(Qt::MetaModifier) ? 8 : 0);
}

class Dock;
class UserSurface;
class UserDock;

class Dock final : public QWidget {
    QTimer timer;
    QImage front, back;
    uint64_t id = 0;
    bool failed = false;
    UserDock *userDock = nullptr;
    bool userOpenShown = false;
    int currentScale = 1;

    bool check(const char *op, int result)
    {
        int trap = blood_last_trap_code();
        if (!trap && result >= 0)
            return true;
        blog(Error, "[%s] %s failed: result=%d trap=%d %s", DOCK_ID, op, result, trap,
             trap ? blood_last_trap_msg() : "");
        timer.stop();
        failed = true;
        return false;
    }

    void step()
    {
        if (!isVisible() || failed || width() < 10 || height() < 10) {
            syncUserDock();
            return;
        }
        int scale = devicePixelRatioF() >= 1.5 ? 2 : 1;
        currentScale = scale;
        QSize pixels = size() * scale;
        if (pixels.width() > 8192 || pixels.height() > 8192 ||
            pixels.width() * pixels.height() > 16777216) {
            syncUserDock();
            return;
        }
        if (back.size() != pixels)
            back = QImage(pixels, QImage::Format_ARGB32_Premultiplied);
        if (back.isNull()) {
            syncUserDock();
            return;
        }
        int r = dock_frame(id, width(), height(), scale, back.bits(), back.sizeInBytes());
        if (!check("frame", r)) {
            syncUserDock();
            return;
        }
        if (r) {
            if (front.isNull())
                blog(Info, "[%s] Blood frame %dx%d @%dx", DOCK_ID, pixels.width(), pixels.height(), scale);
            back.setDevicePixelRatio(scale);
            front.swap(back);
            update();
        }
        syncUserDock();
    }

    void send(Input kind, int a, int b, uint32_t mods = 0)
    {
        if (id && !failed)
            check("input", dock_event(id, kind, mods, a, b));
    }

    void pointer(Input kind, QMouseEvent *e)
    {
        send(kind, qRound(e->position().x()), qRound(e->position().y()),
             modifiers(e->modifiers()) | (uint32_t(e->button()) << 8));
    }

    void showEvent(QShowEvent *) override
    {
        if (failed)
            return;
        if (!id) {
            if (blood_thread_enter() != 0)
                return;
            id = dock_create();
            if (!check("create", id ? 1 : -1)) {
                blood_thread_leave();
                return;
            }
#ifdef DOCK_HAS_RESOURCES
            if (!check("resources", deliverResources(id))) {
                stop();
                return;
            }
#endif
        }
        timer.start(16);
    }

    void hideEvent(QHideEvent *) override { stop(); }
    bool event(QEvent *e) override
    {
        if (e->type() == QEvent::User + QEvent::Close || e->type() == QEvent::Close)
            stop();
        return QWidget::event(e);
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        if (!front.isNull())
            p.drawImage(rect(), front);
    }
    void mouseMoveEvent(QMouseEvent *e) override { pointer(Move, e); }
    void mousePressEvent(QMouseEvent *e) override { pointer(Down, e); }
    void mouseDoubleClickEvent(QMouseEvent *e) override { pointer(Down, e); }
    void mouseReleaseEvent(QMouseEvent *e) override { pointer(Up, e); }
    void wheelEvent(QWheelEvent *e) override
    {
        QPoint d = e->pixelDelta();
        bool pixels = !d.isNull();
        if (!pixels)
            d = e->angleDelta();
        send(Wheel, d.x(), d.y(), modifiers(e->modifiers()) | (pixels ? 16 : 0));
    }
    void keyPressEvent(QKeyEvent *e) override
    {
        auto mods = modifiers(e->modifiers());
        send(Key, e->key(), e->isAutoRepeat() ? 2 : 1, mods);
        for (auto ch : e->text().toUcs4())
            if (ch >= 32 && ch != 127)
                send(Text, ch, 0, mods | (e->isAutoRepeat() ? 16 : 0));
    }
    void keyReleaseEvent(QKeyEvent *e) override { send(Key, e->key(), 0, modifiers(e->modifiers())); }
    void focusInEvent(QFocusEvent *) override { send(Focus, 1, 0); }
    void focusOutEvent(QFocusEvent *) override { send(Focus, 0, 0); }

public:
    Dock()
    {
        setFocusPolicy(Qt::StrongFocus);
        setMouseTracking(true);
        setMinimumSize(180, 126);
        connect(&timer, &QTimer::timeout, this, &Dock::step);
    }
    QSize sizeHint() const override { return {340, 520}; }
    uint64_t bloodId() const { return id; }
    int backingScale() const { return currentScale; }
    bool hasFailed() const { return failed; }
    void ensureUserDock();
    void syncUserDock();
    void userClosed();
    void removeUserDock();
    void stop();
    ~Dock() override { stop(); }
};

class UserDock final : public QDockWidget {
    Dock *host;
public:
    UserDock(const QString &title, QWidget *parent, Dock *h);
    void closeEvent(QCloseEvent *e) override;
};

class UserSurface final : public QWidget {
    QTimer timer;
    QImage front, back;
    Dock *host;
    bool failed = false;

    bool check(const char *op, int result);
    void step();
    void send(Input kind, int a, int b, uint32_t mods = 0);
    void pointer(Input kind, QMouseEvent *e);
    void showEvent(QShowEvent *) override;
    void hideEvent(QHideEvent *) override;
    void paintEvent(QPaintEvent *) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    void keyReleaseEvent(QKeyEvent *e) override;
    void focusInEvent(QFocusEvent *) override;
    void focusOutEvent(QFocusEvent *) override;

public:
    explicit UserSurface(Dock *h);
    QSize sizeHint() const override { return {400, 560}; }
    ~UserSurface() override;
};

bool UserSurface::check(const char *op, int result)
{
    int trap = blood_last_trap_code();
    if (!trap && result >= 0)
        return true;
    blog(Error, "[%s] user %s failed: result=%d trap=%d %s", DOCK_ID, op, result, trap,
         trap ? blood_last_trap_msg() : "");
    timer.stop();
    failed = true;
    return false;
}

UserSurface::UserSurface(Dock *h) : host(h)
{
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    connect(&timer, &QTimer::timeout, this, &UserSurface::step);
}

UserSurface::~UserSurface() { timer.stop(); }

void UserSurface::step()
{
    if (!host || !host->bloodId() || host->hasFailed() || failed || !isVisible() ||
        width() < 10 || height() < 10)
        return;
    int scale = host->backingScale();
    QSize pixels = size() * scale;
    if (pixels.width() > 8192 || pixels.height() > 8192 ||
        pixels.width() * pixels.height() > 16777216)
        return;
    if (back.size() != pixels)
        back = QImage(pixels, QImage::Format_ARGB32_Premultiplied);
    if (back.isNull())
        return;
    int r = dock_user_frame(host->bloodId(), width(), height(), scale, back.bits(), back.sizeInBytes());
    if (!check("frame", r) || !r)
        return;
    back.setDevicePixelRatio(scale);
    front.swap(back);
    update();
}

void UserSurface::send(Input kind, int a, int b, uint32_t mods)
{
    if (!host || !host->bloodId() || host->hasFailed() || failed)
        return;
    int r = dock_user_event(host->bloodId(), kind, mods, a, b);
    int trap = blood_last_trap_code();
    if (trap || r < 0) {
        blog(Error, "[%s] user input failed: result=%d trap=%d %s", DOCK_ID, r, trap,
             trap ? blood_last_trap_msg() : "");
        timer.stop();
        failed = true;
    }
}

void UserSurface::pointer(Input kind, QMouseEvent *e)
{
    send(kind, qRound(e->position().x()), qRound(e->position().y()),
         modifiers(e->modifiers()) | (uint32_t(e->button()) << 8));
}

void UserSurface::showEvent(QShowEvent *) { if (!failed) timer.start(16); }
void UserSurface::hideEvent(QHideEvent *)
{
    timer.stop();
    front = {};
    back = {};
}
void UserSurface::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    if (!front.isNull())
        p.drawImage(rect(), front);
}
void UserSurface::mouseMoveEvent(QMouseEvent *e) { pointer(Move, e); }
void UserSurface::mousePressEvent(QMouseEvent *e) { pointer(Down, e); }
void UserSurface::mouseDoubleClickEvent(QMouseEvent *e) { pointer(Down, e); }
void UserSurface::mouseReleaseEvent(QMouseEvent *e) { pointer(Up, e); }
void UserSurface::wheelEvent(QWheelEvent *e)
{
    QPoint d = e->pixelDelta();
    bool pixels = !d.isNull();
    if (!pixels)
        d = e->angleDelta();
    send(Wheel, d.x(), d.y(), modifiers(e->modifiers()) | (pixels ? 16 : 0));
}
void UserSurface::keyPressEvent(QKeyEvent *e)
{
    auto mods = modifiers(e->modifiers());
    send(Key, e->key(), e->isAutoRepeat() ? 2 : 1, mods);
    for (auto ch : e->text().toUcs4())
        if (ch >= 32 && ch != 127)
            send(Text, ch, 0, mods | (e->isAutoRepeat() ? 16 : 0));
}
void UserSurface::keyReleaseEvent(QKeyEvent *e) { send(Key, e->key(), 0, modifiers(e->modifiers())); }
void UserSurface::focusInEvent(QFocusEvent *) { send(Focus, 1, 0); }
void UserSurface::focusOutEvent(QFocusEvent *) { send(Focus, 0, 0); }

UserDock::UserDock(const QString &title, QWidget *parent, Dock *h) : QDockWidget(title, parent), host(h) {}

void UserDock::closeEvent(QCloseEvent *e)
{
    if (host)
        host->userClosed();
    QDockWidget::closeEvent(e);
}

void Dock::stop()
{
    timer.stop();
    if (userDock)
        userDock->hide();
    userOpenShown = false;
    if (id) {
        dock_destroy(std::exchange(id, 0));
        check("destroy", 0);
        blood_thread_leave();
        blog(Info, "[%s] Blood state released", DOCK_ID);
    }
    front = {};
    back = {};
}

void Dock::userClosed()
{
    if (id && !failed)
        dock_user_close(id);
    userOpenShown = false;
}

void Dock::ensureUserDock()
{
    if (userDock)
        return;
    QWidget *mainw = static_cast<QMainWindow *>(obs_frontend_get_main_window());
    auto *ud = new UserDock(QString(DOCK_TITLE " - User"), mainw, this);
    ud->setObjectName(QString(DOCK_ID ".user"));
    ud->setAllowedAreas(Qt::AllDockWidgetAreas);
    ud->setFeatures(QDockWidget::DockWidgetClosable | QDockWidget::DockWidgetMovable |
                    QDockWidget::DockWidgetFloatable);
    auto *surface = new UserSurface(this);
    surface->setMinimumSize(260, 300);
    ud->setWidget(surface);
    if (!obs_frontend_add_custom_qdock(DOCK_ID ".user", ud)) {
        delete ud;
        return;
    }
    ud->setFloating(true);
    ud->resize(400, 560);
    if (mainw) {
        QRect frame = mainw->frameGeometry();
        QPoint center = frame.center();
        ud->move(center.x() - 200, center.y() - 280);
    }
    userDock = ud;
}

void Dock::syncUserDock()
{
    if (!id || failed) {
        if (userDock && userOpenShown) {
            userDock->hide();
            userOpenShown = false;
        }
        return;
    }
    bool open = dock_user_open(id) != 0;
    if (open && !userOpenShown) {
        ensureUserDock();
        if (userDock) {
            userDock->setFloating(true);
            userDock->show();
            userDock->raise();
            userDock->activateWindow();
            userOpenShown = true;
        }
    } else if (!open && userOpenShown) {
        if (userDock)
            userDock->hide();
        userOpenShown = false;
    }
}

void Dock::removeUserDock()
{
    if (!userDock)
        return;
    userDock->hide();
    obs_frontend_remove_dock(DOCK_ID ".user");
    delete userDock;
    userDock = nullptr;
    userOpenShown = false;
}

#ifdef DOCK_SMOKE
#include "probe.hpp"
#endif
QPointer<Dock> dock;
} // namespace

extern "C" {
void obs_module_set_pointer(obs_module *) {}
uint32_t obs_module_ver() { return (32u << 24) | 4; }
const char *obs_module_name() { return DOCK_TITLE; }

bool obs_module_load()
{
    if (!qApp || !qApp->thread()->isCurrentThread())
        return false;
    dock = new Dock;
    if (!obs_frontend_add_dock_by_id(DOCK_ID, DOCK_TITLE, dock.data())) {
        delete dock.data();
        return false;
    }
    blog(Info, "[%s] registered %s on Qt %s", DOCK_ID, DOCK_TITLE, qVersion());
#ifdef DOCK_SMOKE
    runSmoke(dock.data());
#endif
    return true;
}

void obs_module_unload()
{
    if (dock) {
        dock->stop();
        dock->removeUserDock();
        obs_frontend_remove_dock(DOCK_ID);
    }
}
}
