#pragma once

#include "../core/RecognitionEvent.h"

#include <QDialog>

#include <vector>

class QListWidget;

namespace diploma::ui {

class EventLogDialog final : public QDialog {
    Q_OBJECT

public:
    explicit EventLogDialog(QWidget* parent = nullptr);

    void setEvents(const std::vector<core::RecognitionEvent>& events);

private:
    QListWidget* m_eventsList{nullptr};
};

} // namespace diploma::ui
