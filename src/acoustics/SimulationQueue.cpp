#include "SimulationQueue.h"

#include <QDateTime>
#include <algorithm>
#include <cmath>

namespace prs {

qint64 SimulationQueue::estimateDurationMs(const SimulationWorker::Params& params) {
    const int numSources = std::max(1, params.scene.soundSourceCount());
    const int numListeners = params.selectedListenerIndices.empty()
        ? std::max(1, params.scene.listenerCount())
        : static_cast<int>(params.selectedListenerIndices.size());
    const int numPairs = numSources * numListeners;

    if (params.method == SimMethod::RayTracing) {
        double perPairMs = 250.0 + static_cast<double>(std::max(0, params.nRays)) * 0.002;
        if (params.maxOrder >= 4) {
            int extraOrder = std::min(params.maxOrder - 3, 5);
            perPairMs += 150.0 * std::pow(2.5, extraOrder);
        }
        double totalMs = 50.0 + numPairs * perPairMs;
        return std::clamp<qint64>(static_cast<qint64>(totalMs), 200, 7LL * 24 * 3600 * 1000);
    }

    // DG_2D / DG_3D wave solver heuristic from room bounding box, polynomial order, and max frequency
    Vec3f roomSize(5.0f, 5.0f, 3.0f);
    if (!params.modelVertices.empty()) {
        Vec3f lo = params.modelVertices[0];
        Vec3f hi = params.modelVertices[0];
        for (const auto& v : params.modelVertices) {
            lo = lo.cwiseMin(v);
            hi = hi.cwiseMax(v);
        }
        Vec3f ext = hi - lo;
        if (ext.x() > 1e-3f && ext.y() > 1e-3f)
            roomSize = Vec3f(std::max(ext.x(), 0.2f), std::max(ext.y(), 0.2f), std::max(ext.z(), 0.2f));
    }

    const double N = std::clamp(params.dgPolyOrder, 1, 6);
    const double freq = std::clamp(static_cast<double>(params.dgMaxFrequency), 50.0, 20000.0);
    const double h = 343.0 / (freq * (2.0 * N + 1.0)) * 0.8;

    double totalSec = 0.2;
    if (params.method == SimMethod::DG_2D) {
        const double elements = std::max(1.0, (double(roomSize.x()) * roomSize.y()) / (std::sqrt(3.0) / 4.0 * h * h));
        const double Np = (N + 1.0) * (N + 2.0) / 2.0;
        const double dofs = elements * Np;
        const double dt = 0.5 * (0.28 * h) / (343.0 * (N + 1.0) * (N + 1.0));
        const double diag = std::hypot(double(roomSize.x()), double(roomSize.y()));
        const double simDur = std::clamp(3.0 * diag / 343.0, 0.1, 2.0);
        const double nSteps = simDur / std::max(dt, 1e-9);
        const double meshSec = elements * 2.0e-5;
        const double solveSecPerPair = (dofs * nSteps) * 1.5e-8;
        totalSec = meshSec + numPairs * solveSecPerPair;
    } else {
        const double elements = std::max(1.0, 6.0 * double(roomSize.x()) * roomSize.y() * roomSize.z() / (h * h * h) * 0.65);
        const double Np = (N + 1.0) * (N + 2.0) * (N + 3.0) / 6.0;
        const double dofs = elements * Np;
        const double dt = 0.5 * (0.60 * h) / (343.0 * (N + 1.0) * (N + 1.0));
        const double diag = roomSize.norm();
        const double simDur = std::clamp(3.0 * diag / 343.0, 0.1, 2.0);
        const double nSteps = simDur / std::max(dt, 1e-9);
        const double meshSec = elements * 5.0e-5;
        const double solveSecPerPair = (dofs * nSteps) * 2.5e-8;
        totalSec = meshSec + numPairs * solveSecPerPair;
    }

    constexpr double kMaxMs = static_cast<double>(7LL * 24 * 3600 * 1000);
    double totalMs = std::clamp(totalSec * 1000.0, 500.0, kMaxMs);
    return static_cast<qint64>(totalMs);
}

QString SimulationQueue::formatApproxHoursMinutes(qint64 durationMs, bool approximate) {
    if (durationMs < 60'000)
        return QStringLiteral("< 1m");

    const qint64 totalMinutes = std::max<qint64>(1, (durationMs + 30'000) / 60'000);
    const qint64 hours = totalMinutes / 60;
    const qint64 mins = totalMinutes % 60;
    const QString prefix = approximate ? QStringLiteral("~") : QString();

    if (hours == 0)
        return QStringLiteral("%1%2m").arg(prefix).arg(mins);
    if (mins == 0)
        return QStringLiteral("%1%2h").arg(prefix).arg(hours);
    return QStringLiteral("%1%2h %3m").arg(prefix).arg(hours).arg(mins);
}

qint64 SimulationQueue::computeLiveRemainingMsLocked(const JobInfo& job, qint64 nowMs) const {
    if (job.status == JobStatus::Queued)
        return job.initialEstimateMs;
    if (job.status != JobStatus::Running)
        return 0;

    if (job.id == currentJobId_ && smoothedWorkTotalMs_ > 0.0 && workBaselinePct_ >= 0) {
        if (job.progressPercent >= 95)
            return 0;
        const qint64 workElapsedMs = std::max<qint64>(0, nowMs - workBaselineMs_);
        const double span = static_cast<double>(std::max(1, 90 - workBaselinePct_));
        const double nextTickDone = std::clamp(
            static_cast<double>(std::max(1, lastTickPct_ - workBaselinePct_ + 2)) / span,
            0.01, 1.0);
        const double totalWorkMs = std::max(
            smoothedWorkTotalMs_,
            static_cast<double>(workElapsedMs) / nextTickDone);
        return std::max<qint64>(0, static_cast<qint64>(totalWorkMs - workElapsedMs));
    }

    const qint64 totalElapsedMs = (job.startedAtMs > 0) ? std::max<qint64>(0, nowMs - job.startedAtMs) : 0;
    if (job.initialEstimateMs > totalElapsedMs)
        return job.initialEstimateMs - totalElapsedMs;
    return -1;
}

SimulationQueue::SimulationQueue(QObject* parent)
    : QObject(parent) {}

SimulationQueue::~SimulationQueue() {
    {
        QMutexLocker lock(&mutex_);
        pending_.clear();
        if (currentWorker_) {
            currentWorker_->cancel();
        }
    }
    if (workerThread_) {
        workerThread_->quit();
        workerThread_->wait();
    }
    delete currentWorker_;
    currentWorker_ = nullptr;
    delete workerThread_;
    workerThread_ = nullptr;
}

int SimulationQueue::enqueue(const SimulationWorker::Params& params, const QString& description) {
    QMutexLocker lock(&mutex_);
    int id = nextJobId_++;
    pending_.push_back({id, params});

    JobInfo info;
    info.id = id;
    info.description = description;
    info.status = JobStatus::Queued;
    info.initialEstimateMs = estimateDurationMs(params);
    info.estimatedRemainingMs = info.initialEstimateMs;
    allJobs_.push_back(info);

    lock.unlock();
    emit queueChanged();

    QMetaObject::invokeMethod(this, &SimulationQueue::processNext, Qt::QueuedConnection);
    return id;
}

void SimulationQueue::cancelCurrent() {
    QMutexLocker lock(&mutex_);
    if (currentWorker_) {
        currentWorker_->cancel();
    }
}

void SimulationQueue::cancelAll() {
    QMutexLocker lock(&mutex_);
    for (auto& [id, _] : pending_) {
        for (auto& j : allJobs_) {
            if (j.id == id) j.status = JobStatus::Cancelled;
        }
    }
    pending_.clear();
    if (currentWorker_) {
        currentWorker_->cancel();
    }
    lock.unlock();
    emit queueChanged();
}

void SimulationQueue::removeCompleted(int jobId) {
    QMutexLocker lock(&mutex_);
    allJobs_.erase(
        std::remove_if(allJobs_.begin(), allJobs_.end(),
            [jobId](const JobInfo& j) {
                return j.id == jobId &&
                       (j.status == JobStatus::Completed ||
                        j.status == JobStatus::Failed ||
                        j.status == JobStatus::Cancelled);
            }),
        allJobs_.end());
    lock.unlock();
    emit queueChanged();
}

int SimulationQueue::queueSize() const {
    QMutexLocker lock(&mutex_);
    return static_cast<int>(pending_.size());
}

bool SimulationQueue::isRunning() const {
    QMutexLocker lock(&mutex_);
    return currentWorker_ != nullptr;
}

std::vector<SimulationQueue::JobInfo> SimulationQueue::allJobs() const {
    QMutexLocker lock(&mutex_);
    std::vector<JobInfo> copy = allJobs_;
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    for (auto& j : copy) {
        if (j.status == JobStatus::Running)
            j.estimatedRemainingMs = computeLiveRemainingMsLocked(j, nowMs);
    }
    return copy;
}

std::optional<SimulationQueue::JobInfo> SimulationQueue::currentJob() const {
    QMutexLocker lock(&mutex_);
    if (currentJobId_ < 0) return std::nullopt;
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    for (const auto& j : allJobs_) {
        if (j.id == currentJobId_) {
            JobInfo copy = j;
            copy.estimatedRemainingMs = computeLiveRemainingMsLocked(copy, nowMs);
            return copy;
        }
    }
    return std::nullopt;
}

void SimulationQueue::processNext() {
    QMutexLocker lock(&mutex_);
    if (currentWorker_ || pending_.empty()) return;

    auto [id, params] = pending_.front();
    pending_.pop_front();
    currentJobId_ = id;

    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    workBaselinePct_ = -1;
    workBaselineMs_ = 0;
    lastTickPct_ = 0;
    lastTickMs_ = nowMs;
    smoothedWorkTotalMs_ = -1.0;

    for (auto& j : allJobs_) {
        if (j.id == id) {
            j.status = JobStatus::Running;
            j.startedAtMs = nowMs;
            j.estimatedRemainingMs = j.initialEstimateMs;
            break;
        }
    }

    workerThread_ = new QThread;
    currentWorker_ = new SimulationWorker(params);
    currentWorker_->moveToThread(workerThread_);

    connect(workerThread_, &QThread::started, currentWorker_, &SimulationWorker::process);
    connect(currentWorker_, &SimulationWorker::progressChanged, this, &SimulationQueue::onWorkerProgress);
    connect(currentWorker_, &SimulationWorker::finished, this, &SimulationQueue::onWorkerFinished);
    connect(currentWorker_, &SimulationWorker::error, this, &SimulationQueue::onWorkerError);

    QString desc;
    for (auto& j : allJobs_) {
        if (j.id == id) { desc = j.description; break; }
    }

    lock.unlock();
    emit jobStarted(id, desc);
    emit queueChanged();
    workerThread_->start();
}

void SimulationQueue::onWorkerProgress(int percent, const QString& message) {
    QMutexLocker lock(&mutex_);
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();

    for (auto& j : allJobs_) {
        if (j.id == currentJobId_) {
            j.progressPercent = percent;
            j.progressMessage = message;

            if (workBaselinePct_ < 0 && percent >= 10) {
                if (percent <= 15) {
                    workBaselinePct_ = percent;
                    workBaselineMs_ = nowMs;
                } else {
                    workBaselinePct_ = 0;
                    workBaselineMs_ = (j.startedAtMs > 0) ? j.startedAtMs : nowMs;
                }
                lastTickPct_ = percent;
                lastTickMs_ = nowMs;
            } else if (workBaselinePct_ >= 0 && percent > workBaselinePct_ && percent < 95) {
                const qint64 workElapsedMs = nowMs - workBaselineMs_;
                if (percent > lastTickPct_ && workElapsedMs >= 150) {
                    const double span = static_cast<double>(std::max(1, 90 - workBaselinePct_));
                    const double done = std::clamp(
                        static_cast<double>(percent - workBaselinePct_) / span,
                        0.01, 1.0);
                    const double instantTotalMs = static_cast<double>(workElapsedMs) / done;
                    if (smoothedWorkTotalMs_ < 0.0)
                        smoothedWorkTotalMs_ = instantTotalMs;
                    else
                        smoothedWorkTotalMs_ = 0.65 * smoothedWorkTotalMs_ + 0.35 * instantTotalMs;
                    lastTickPct_ = percent;
                    lastTickMs_ = nowMs;
                }
            }

            j.estimatedRemainingMs = computeLiveRemainingMsLocked(j, nowMs);
            break;
        }
    }
    int id = currentJobId_;
    lock.unlock();
    emit jobProgress(id, percent, message);
    emit queueChanged();
}

void SimulationQueue::onWorkerFinished(const QString& outputDir) {
    QMutexLocker lock(&mutex_);
    int id = currentJobId_;
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    for (auto& j : allJobs_) {
        if (j.id == id) {
            j.status = JobStatus::Completed;
            j.outputDir = outputDir;
            j.progressPercent = 100;
            j.finishedAtMs = nowMs;
            j.estimatedRemainingMs = 0;
            break;
        }
    }

    if (workerThread_) {
        workerThread_->quit();
        workerThread_->wait();
        delete currentWorker_;
        currentWorker_ = nullptr;
        workerThread_->deleteLater();
        workerThread_ = nullptr;
    }
    currentJobId_ = -1;

    lock.unlock();
    emit jobFinished(id, outputDir);
    emit queueChanged();

    QMetaObject::invokeMethod(this, &SimulationQueue::processNext, Qt::QueuedConnection);
}

void SimulationQueue::onWorkerError(const QString& message) {
    QMutexLocker lock(&mutex_);
    if (!workerThread_) return;
    int id = currentJobId_;
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    for (auto& j : allJobs_) {
        if (j.id == id) {
            j.status = (message == "Cancelled") ? JobStatus::Cancelled : JobStatus::Failed;
            j.errorMessage = message;
            j.finishedAtMs = nowMs;
            j.estimatedRemainingMs = 0;
            break;
        }
    }

    workerThread_->quit();
    workerThread_->wait();
    delete currentWorker_;
    currentWorker_ = nullptr;
    workerThread_->deleteLater();
    workerThread_ = nullptr;
    currentJobId_ = -1;

    lock.unlock();
    emit jobError(id, message);
    emit queueChanged();

    QMetaObject::invokeMethod(this, &SimulationQueue::processNext, Qt::QueuedConnection);
}

} // namespace prs
