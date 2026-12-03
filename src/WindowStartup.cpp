#include "WindowStartup.h"
#include <QJSEngine>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQmlIncubationController>
#include <QQmlIncubator>
#include <QQuickWindow>
#include <QTimer>
#include <QWindow>

using namespace Qt::StringLiterals;

namespace
{
QString errorText(const QList<QQmlError> &errors)
{
    QStringList lines;
    for (const auto &error : errors)
        lines.append(error.toString());
    return lines.join(u'\n');
}
}

// Builds incubating objects for one slice on each event loop turn while any are left.
class WindowStartup::Controller final : public QQmlIncubationController
{
public:
    Controller()
    {
        m_slices.setInterval(0);
        QObject::connect(&m_slices, &QTimer::timeout, &m_slices, [this] {
            incubateFor(WindowStartup::sliceMs);
            if (!incubatingObjectCount())
                m_slices.stop();
        });
    }

    // Continues objects that another controller left incubating.
    void resume()
    {
        if (incubatingObjectCount())
            m_slices.start();
    }

protected:
    void incubatingObjectCountChanged(int count) override
    {
        if (count)
            m_slices.start();
        else
            m_slices.stop();
    }

private:
    QTimer m_slices;
};

class WindowStartup::Incubator final : public QQmlIncubator
{
public:
    Incubator(WindowStartup *startup, QObject *parent)
        : QQmlIncubator(QQmlIncubator::Asynchronous)
        , m_startup(startup)
        , m_parent(parent)
    {
    }

protected:
    void setInitialState(QObject *object) override
    {
        // QObject::setParent, also for a window: QWindow::setParent takes a parent window.
        if (m_parent)
            static_cast<QObject *>(object)->setParent(m_parent);
    }

    void statusChanged(Status status) override
    {
        if (status == Ready)
            m_startup->incubated();
        else if (status == Error)
            m_startup->fail(errorText(errors()));
    }

private:
    WindowStartup *m_startup;
    QPointer<QObject> m_parent;
};

WindowStartup::WindowStartup(QQmlEngine *engine, QObject *parent)
    : QObject(parent)
    , m_engine(engine)
    , m_controller(std::make_unique<Controller>())
{
}

WindowStartup::~WindowStartup()
{
    // Clearing a running incubator deletes the part-built window.
    m_incubator.reset();
    if (m_engine && m_engine->incubationController() == m_controller.get())
        m_engine->setIncubationController(nullptr);
    delete m_progress.data();
}

bool WindowStartup::start(QQmlComponent *progress, QQmlComponent *window, QObject *parent)
{
    if (m_running || !m_engine || !progress || !window)
        return false;
    if (!progress->isReady() || window->isError()) {
        qWarning().noquote() << "Cannot start the window:" << errorText(progress->errors() + window->errors());
        return false;
    }
    m_progress = progress->create();
    if (!m_progress) {
        qWarning().noquote() << "Cannot show the progress window:" << errorText(progress->errors());
        return false;
    }
    m_window = window;
    m_parent = parent;
    m_running = true;
    Q_EMIT progressWindowChanged();
    Q_EMIT runningChanged();
    // Creating the window's objects is one step that a slice cannot split, so the build waits
    // until the progress window has drawn, or for at most progressWaitMs if it does not draw.
    auto begun = std::make_shared<bool>(false);
    const auto begin = [this, begun] {
        if (*begun || !m_running)
            return;
        *begun = true;
        buildWhenReady();
    };
    if (auto *shown = qobject_cast<QQuickWindow *>(m_progress.data()))
        connect(shown, &QQuickWindow::frameSwapped, this, begin, Qt::SingleShotConnection);
    QTimer::singleShot(progressWaitMs, this, begin);
    return true;
}

void WindowStartup::buildWhenReady()
{
    if (!m_window || !m_window->isLoading()) {
        build();
        return;
    }
    // A component that compiles asynchronously builds once it is ready.
    auto connection = std::make_shared<QMetaObject::Connection>();
    *connection = connect(m_window, &QQmlComponent::statusChanged, this, [this, connection](QQmlComponent::Status status) {
        if (status == QQmlComponent::Loading)
            return;
        disconnect(*connection);
        if (status == QQmlComponent::Ready)
            build();
        else
            fail(errorText(m_window ? m_window->errors() : QList<QQmlError>()));
    });
}

QObject *WindowStartup::progressWindow() const
{
    return m_progress;
}

bool WindowStartup::running() const
{
    return m_running;
}

void WindowStartup::build()
{
    if (!m_window || !m_engine) {
        fail(u"The window component is gone"_s);
        return;
    }
    if (m_engine->incubationController() != m_controller.get()) {
        m_engine->setIncubationController(m_controller.get());
        m_controller->resume();
    }
    m_incubator = std::make_unique<Incubator>(this, m_parent);
    m_window->create(*m_incubator);
}

void WindowStartup::incubated()
{
    QObject *window = m_incubator->object();
    if (m_parent)
        QJSEngine::setObjectOwnership(window, QJSEngine::JavaScriptOwnership);
    // The window takes over the focus from the progress window it replaces.
    if (auto *shown = qobject_cast<QWindow *>(window); shown && shown->isVisible())
        shown->requestActivate();
    m_running = false;
    Q_EMIT runningChanged();
    Q_EMIT ready(window);
    closeProgress();
}

void WindowStartup::fail(const QString &errors)
{
    qWarning().noquote() << "Cannot build the window:" << errors;
    m_running = false;
    Q_EMIT runningChanged();
    Q_EMIT failed(errors);
    closeProgress();
}

void WindowStartup::closeProgress()
{
    if (!m_progress)
        return;
    if (auto *shown = qobject_cast<QWindow *>(m_progress.data()))
        shown->hide();
    m_progress->deleteLater();
    m_progress.clear();
    Q_EMIT progressWindowChanged();
}
