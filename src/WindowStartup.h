#pragma once
#include <QObject>
#include <QPointer>
#include <memory>

class QQmlComponent;
class QQmlEngine;

// Opens a window in two steps (JOPL-0229). It shows a small progress window at once, then builds
// the large window in short slices between event loop turns, so the progress window keeps
// drawing and no slice holds the GUI thread for long. When the large window is complete it is
// shown, `ready` sends it, and the progress window closes. The app opens Main this way, and so
// does the large library benchmark.
//
// While a start runs, the engine's incubation controller is the startup's own. It stays
// installed afterwards, so the asynchronous loaders in the window keep their slices too.
class WindowStartup : public QObject
{
    Q_OBJECT
    // The progress window of the running start, or null.
    Q_PROPERTY(QObject *progressWindow READ progressWindow NOTIFY progressWindowChanged)
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
public:
    explicit WindowStartup(QQmlEngine *engine, QObject *parent = nullptr);
    ~WindowStartup() override;

    // Shows an instance of `progress` and starts to build an instance of `window` in its
    // creation context. With a `parent`, the built window gets it as its QObject parent and
    // JavaScript ownership, as createObject gives; without one, the receiver of `ready` owns it.
    // Returns false when a start is running or a component is missing or has errors.
    Q_INVOKABLE bool start(QQmlComponent *progress, QQmlComponent *window, QObject *parent = nullptr);

    QObject *progressWindow() const;
    bool running() const;

    // The longest slice of building, in ms.
    static constexpr int sliceMs = 10;
    // The longest wait for the progress window's first frame before the build begins, in ms.
    static constexpr int progressWaitMs = 100;

Q_SIGNALS:
    void progressWindowChanged();
    void runningChanged();
    void ready(QObject *window);
    void failed(const QString &errors);

private:
    class Controller;
    class Incubator;

    void buildWhenReady();
    void build();
    void incubated();
    void fail(const QString &errors);
    void closeProgress();

    QPointer<QQmlEngine> m_engine;
    std::unique_ptr<Controller> m_controller;
    std::unique_ptr<Incubator> m_incubator;
    QPointer<QQmlComponent> m_window;
    QPointer<QObject> m_parent;
    QPointer<QObject> m_progress;
    bool m_running = false;
};
