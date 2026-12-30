// Explicit opt-in only. Capture this widget, never the OBS scene or window.
static void runSmoke(QWidget *w)
{
    const auto path = qEnvironmentVariable("BLOOD_CHAT_DOCK_GRAB");
    if (path.isEmpty())
        return;
    QTimer::singleShot(2500, w, [w, path] {
        if (auto *panel = qobject_cast<QDockWidget *>(w->parentWidget())) {
            panel->show();
            panel->raise();
        }
        QTimer::singleShot(1800, w, [w, path] {
            bool saved = w->isVisible() && w->grab().save(path, "PNG");
            blog(Info, "[%s] widget grab saved=%d", DOCK_ID, saved);
        });
    });
}
