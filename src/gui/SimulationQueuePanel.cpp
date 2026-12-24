#include "SimulationQueuePanel.h"

#include <QDateTime>
#include <QDesktopServices>
#include <QHBoxLayout>
#include <QTimerEvent>
#include <QUrl>
#include <algorithm>

namespace prs {

SimulationQueuePanel::SimulationQueuePanel(SimulationQueue* queue, QWidget* parent)
    : QWidget(parent), queue_(queue)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->setSpacing(4);

    auto* headerLayout = new QHBoxLayout;
    auto* titleLabel = new QLabel("Simulation Queue");
    titleLabel->setStyleSheet("font-weight: bold;");
    headerLayout->addWidget(titleLabel);
    headerLayout->addStretch();

    cancelBtn_ = new QPushButton("Cancel Current");
    cancelBtn_->setFixedWidth(110);
    cancelBtn_->setEnabled(false);
    headerLayout->addWidget(cancelBtn_);

    cancelAllBtn_ = new QPushButton("Cancel All");
    cancelAllBtn_->setFixedWidth(80);
    cancelAllBtn_->setEnabled(false);
    headerLayout->addWidget(cancelAllBtn_);

    layout->addLayout(headerLayout);

    progressBar_ = new QProgressBar;
    progressBar_->setRange(0, 100);
    progressBar_->setValue(0);
    progressBar_->setTextVisible(true);
    progressBar_->setFixedHeight(18);
    layout->addWidget(progressBar_);

    auto* statusRow = new QHBoxLayout;
    statusRow->setContentsMargins(0, 0, 0, 0);
    statusRow->setSpacing(8);

    statusLabel_ = new QLabel("No simulations running");
    statusLabel_->setStyleSheet("font-size: 11px;");
    statusRow->addWidget(statusLabel_, 1);

    timerLabel_ = new QLabel;
    timerLabel_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    timerLabel_->setStyleSheet("font-size: 11px;");
    statusRow->addWidget(timerLabel_);

    layout->addLayout(statusRow);

    jobList_ = new QListWidget;
    jobList_->setAlternatingRowColors(true);
    layout->addWidget(jobList_);

    connect(cancelBtn_, &QPushButton::clicked, queue_, &SimulationQueue::cancelCurrent);
    connect(cancelAllBtn_, &QPushButton::clicked, queue_, &SimulationQueue::cancelAll);
    connect(queue_, &SimulationQueue::queueChanged, this, &SimulationQueuePanel::refreshList);

    connect(jobList_, &QListWidget::itemDoubleClicked, [this](QListWidgetItem* item) {
        QString dir = item->data(Qt::UserRole).toString();
        if (!dir.isEmpty())
            emit openResults(dir);
    });

    refreshList();
}

void SimulationQueuePanel::timerEvent(QTimerEvent* event) {
    if (event->timerId() == refreshTimerId_) {
        refreshList();
        return;
    }
    QWidget::timerEvent(event);
}

void SimulationQueuePanel::refreshList() {
    const auto jobs = queue_->allJobs();
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();

    const bool rebuildRows = (jobList_->count() != static_cast<int>(jobs.size()));
    if (rebuildRows)
        jobList_->clear();

    bool anyRunning = false;
    bool anyQueued = false;
    qint64 queuedEstimateMs = 0;

    for (int idx = 0; idx < static_cast<int>(jobs.size()); ++idx) {
        const auto& j = jobs[idx];
        QString statusStr;
        switch (j.status) {
        case SimulationQueue::JobStatus::Queued:
            if (j.initialEstimateMs >= 0) {
                statusStr = QString("[Queued \u00B7 %1]")
                    .arg(SimulationQueue::formatApproxHoursMinutes(j.initialEstimateMs, true));
                queuedEstimateMs += j.initialEstimateMs;
            } else {
                statusStr = "[Queued]";
            }
            anyQueued = true;
            break;
        case SimulationQueue::JobStatus::Running: {
            if (j.estimatedRemainingMs >= 0) {
                statusStr = QString("[Running %1% \u00B7 %2 left]")
                    .arg(j.progressPercent)
                    .arg(SimulationQueue::formatApproxHoursMinutes(j.estimatedRemainingMs, true));
            } else {
                const qint64 elapsedMs = (j.startedAtMs > 0) ? std::max<qint64>(0, nowMs - j.startedAtMs) : 0;
                statusStr = QString("[Running %1% \u00B7 %2]")
                    .arg(j.progressPercent)
                    .arg(SimulationQueue::formatApproxHoursMinutes(elapsedMs, false));
            }
            anyRunning = true;
            break;
        }
        case SimulationQueue::JobStatus::Completed:
            if (j.startedAtMs > 0 && j.finishedAtMs >= j.startedAtMs) {
                statusStr = QString("[Done \u00B7 %1]")
                    .arg(SimulationQueue::formatApproxHoursMinutes(j.finishedAtMs - j.startedAtMs, false));
            } else {
                statusStr = "[Done]";
            }
            break;
        case SimulationQueue::JobStatus::Failed:
            statusStr = "[Failed]";
            break;
        case SimulationQueue::JobStatus::Cancelled:
            statusStr = "[Cancelled]";
            break;
        }

        const QString rowText = QString("%1 %2").arg(statusStr, j.description);
        QListWidgetItem* item = nullptr;
        if (rebuildRows) {
            item = new QListWidgetItem(rowText);
            jobList_->addItem(item);
        } else {
            item = jobList_->item(idx);
            if (item->text() != rowText)
                item->setText(rowText);
        }

        item->setData(Qt::UserRole, j.outputDir);
        item->setToolTip(j.status == SimulationQueue::JobStatus::Completed
                             ? QStringLiteral("Double-click to view results and metrics")
                             : QString());
    }

    cancelBtn_->setEnabled(anyRunning);
    cancelAllBtn_->setEnabled(anyRunning || anyQueued);

    if (anyRunning) {
        if (refreshTimerId_ == 0)
            refreshTimerId_ = startTimer(1000);

        auto current = queue_->currentJob();
        if (current) {
            progressBar_->setValue(current->progressPercent);
            statusLabel_->setText(current->progressMessage);

            const qint64 elapsedMs = (current->startedAtMs > 0)
                ? std::max<qint64>(0, nowMs - current->startedAtMs)
                : 0;
            const QString elapsedStr = SimulationQueue::formatApproxHoursMinutes(elapsedMs, false);
            if (current->estimatedRemainingMs >= 0) {
                const QString remStr = SimulationQueue::formatApproxHoursMinutes(current->estimatedRemainingMs, true);
                timerLabel_->setText(QString("Elapsed: %1 \u00B7 %2 left").arg(elapsedStr, remStr));
            } else {
                timerLabel_->setText(QString("Elapsed: %1 \u00B7 Estimating...").arg(elapsedStr));
            }
        }
    } else {
        if (refreshTimerId_ != 0) {
            killTimer(refreshTimerId_);
            refreshTimerId_ = 0;
        }
        progressBar_->setValue(0);
        statusLabel_->setText(jobs.empty() ? "No simulations running"
                                           : "Queue idle");
        if (anyQueued && queuedEstimateMs > 0) {
            timerLabel_->setText(QString("Est. queue: %1")
                .arg(SimulationQueue::formatApproxHoursMinutes(queuedEstimateMs, true)));
        } else {
            timerLabel_->clear();
        }
    }
}

} // namespace prs
