#include "SimulationQueueWindow.h"
#include "SimulationQueuePanel.h"
#include "acoustics/SimulationQueue.h"

#include <QCloseEvent>

namespace prs {

SimulationQueueWindow::SimulationQueueWindow(SimulationQueue* queue, QWidget* parent)
    : QMainWindow(parent)
{
    setWindowTitle("Simulation Queue");
    resize(520, 320);
    panel_ = new SimulationQueuePanel(queue, this);
    setCentralWidget(panel_);
}

void SimulationQueueWindow::closeEvent(QCloseEvent* event) {
    if (allowClose_) {
        event->accept();
        return;
    }
    hide();
    event->ignore();
}

} // namespace prs
