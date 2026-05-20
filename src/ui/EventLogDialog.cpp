#include "EventLogDialog.h"

#include <QDialogButtonBox>
#include <QListWidget>
#include <QVBoxLayout>

namespace diploma::ui {

EventLogDialog::EventLogDialog(QWidget* parent)
    : QDialog(parent) {
    setWindowTitle("Event Log");
    resize(760, 520);

    auto* rootLayout = new QVBoxLayout{this};
    rootLayout->setContentsMargins(18, 18, 18, 18);
    rootLayout->setSpacing(12);

    m_eventsList = new QListWidget{this};
    m_eventsList->setSelectionMode(QAbstractItemView::NoSelection);

    auto* buttonBox = new QDialogButtonBox{QDialogButtonBox::Close, this};

    rootLayout->addWidget(m_eventsList, 1);
    rootLayout->addWidget(buttonBox);

    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(buttonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
}

void EventLogDialog::setEvents(const std::vector<core::RecognitionEvent>& events) {
    m_eventsList->clear();

    for (const auto& event : events) {
        const QString text =
            QString::fromStdString(event.occurredAt)
            + "\n"
            + QString::fromStdString(event.personName)
            + " | "
            + QString::fromStdString(event.cameraName)
            + "\n"
            + QString::fromStdString(event.message)
            + " | score "
            + QString::number(event.similarity, 'f', 2);

        m_eventsList->addItem(text);
    }
}

} // namespace diploma::ui
