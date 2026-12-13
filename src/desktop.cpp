#include "board.hpp"

#include <QApplication>
#include <QColor>
#include <QComboBox>
#include <QDate>
#include <QDir>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QPalette>
#include <QPushButton>
#include <QTableWidget>
#include <QVariant>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <exception>
#include <filesystem>
#include <stdexcept>

namespace {

constexpr auto deadlineFormat = "dd-MM-yyyy";

QString displayDeadline(const std::string& deadline) {
    return QDate::fromString(QString::fromStdString(deadline), Qt::ISODate).toString(deadlineFormat);
}

board::Workspace demoWorkspace() {
    return {
        {{1, "Пиццерия"}, {2, "Плейлисты"}, {3, "Курсач"}},
        {{1, "Стайлз"}, {2, "Фрама"}, {3, "Я"}},
        {
            board::Task(1, {1, 1, "Проверить маркировки", "2026-12-14", "low", "doing"}),
            board::Task(2, {2, 2, "Дослушать MiMiMaMoMu", "2026-12-15", "high", "doing"}),
            board::Task(3, {3, 3, "Доделать курсовую", "2026-12-13", "normal", "done"}),
        },
    };
}

class TaskWindow final : public QWidget {
public:
    explicit TaskWindow(board::TaskService& service) : service_(service) {
        setWindowTitle("Taskboard");
        resize(850, 560);
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(16, 16, 16, 16);
        layout->setSpacing(12);
        auto* actions = new QHBoxLayout;
        layout->addLayout(actions);
        auto* addProject = new QPushButton("Добавить проект");
        auto* addMember = new QPushButton("Добавить участника");
        actions->addWidget(addProject);
        actions->addWidget(addMember);
        actions->addWidget(&filter_);
        table_.setHorizontalHeaderLabels({"Приоритет", "Задача", "Проект", "Исполнитель", "Дедлайн", "Статус"});
        table_.setEditTriggers(QAbstractItemView::NoEditTriggers);
        table_.setSelectionBehavior(QAbstractItemView::SelectRows);
        table_.setAlternatingRowColors(true);
        table_.setShowGrid(false);
        table_.verticalHeader()->setVisible(false);
        table_.verticalHeader()->setDefaultSectionSize(34);
        table_.horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
        table_.horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        layout->addWidget(&table_);

        auto* editor = new QFormLayout;
        layout->addLayout(editor);
        title_.setMaxLength(120);
        deadline_.setPlaceholderText("ДД-ММ-ГГГГ");
        priority_.addItem("Обычный", QStringLiteral("normal"));
        priority_.addItem("Низкий", QStringLiteral("low"));
        priority_.addItem("Высокий", QStringLiteral("high"));
        status_.addItem("К работе", QStringLiteral("todo"));
        status_.addItem("В работе", QStringLiteral("doing"));
        status_.addItem("Готово", QStringLiteral("done"));
        editor->addRow("Задача", &title_);
        editor->addRow("Проект", &project_);
        editor->addRow("Исполнитель", &member_);
        editor->addRow("Дедлайн", &deadline_);
        editor->addRow("Приоритет", &priority_);
        editor->addRow("Статус", &status_);
        auto* save = new QPushButton("Сохранить задачу");
        save->setObjectName("saveTask");
        auto* reset = new QPushButton("Новая задача");
        editor->addRow(save, reset);

        connect(addProject, &QPushButton::clicked, this, [this] { addName(true); });
        connect(addMember, &QPushButton::clicked, this, [this] { addName(false); });
        connect(save, &QPushButton::clicked, this, [this] { saveTask(); });
        connect(reset, &QPushButton::clicked, this, [this] { resetEditor(); });
        connect(&filter_, &QComboBox::currentIndexChanged, this, [this] { refreshTable(); });
        connect(&table_, &QTableWidget::cellDoubleClicked, this, [this](int row, int) { editTask(row); });
        refreshChoices();
    }

private:
    static QString nameOf(const std::vector<board::NamedItem>& items, int id) {
        const auto item = std::ranges::find(items, id, &board::NamedItem::id);
        return item == items.end() ? QString("—") : QString::fromStdString(item->name);
    }

    static void fillChoices(QComboBox& choices, const std::vector<board::NamedItem>& items,
                            const QString& first = {}) {
        const QVariant selected = choices.currentData();
        choices.clear();
        if (!first.isEmpty()) choices.addItem(first, 0);
        for (const auto& item : items) choices.addItem(QString::fromStdString(item.name), item.id);
        if (const int index = choices.findData(selected); index >= 0) choices.setCurrentIndex(index);
    }

    void refreshChoices() {
        const auto& workspace = service_.workspace();
        fillChoices(filter_, workspace.projects, "Все проекты");
        fillChoices(project_, workspace.projects);
        fillChoices(member_, workspace.members, "Не назначен");
        refreshTable();
    }

    void refreshTable() {
        const auto& workspace = service_.workspace();
        const int filter = filter_.currentData().toInt();
        table_.setRowCount(0);
        for (const auto& task : workspace.tasks) {
            const auto& fields = task.details();
            if (filter && fields.project != filter) continue;
            const int row = table_.rowCount();
            table_.insertRow(row);
            const auto priorityLabel = priority_.itemText(priority_.findData(QString::fromStdString(fields.priority)));
            QString prioritySymbol = "●";
            if (fields.priority == "high") prioritySymbol = "▲";
            if (fields.priority == "low") prioritySymbol = "▼";
            const QStringList values{prioritySymbol + "  " + priorityLabel, QString::fromStdString(fields.title),
                nameOf(workspace.projects, fields.project), nameOf(workspace.members, fields.member),
                displayDeadline(fields.deadline), status_.itemText(status_.findData(QString::fromStdString(fields.status)))};
            for (int column = 0; column < values.size(); ++column) {
                auto* cell = new QTableWidgetItem(values[column]);
                cell->setData(Qt::UserRole, task.id());
                if (column == 0) {
                    cell->setForeground(QColor("#ffb67c"));
                }
                if (column == 5) {
                    cell->setTextAlignment(Qt::AlignCenter);
                    if (fields.status == "doing") {
                        cell->setBackground(QColor("#493b30"));
                        cell->setForeground(QColor("#ffd09f"));
                    } else if (fields.status == "done") {
                        cell->setBackground(QColor("#2b3934"));
                        cell->setForeground(QColor("#b3d5c4"));
                    }
                }
                if (column == 1 && fields.status == "done") {
                    auto font = cell->font();
                    font.setStrikeOut(true);
                    cell->setFont(font);
                    cell->setForeground(QColor("#b9b5b1"));
                }
                table_.setItem(row, column, cell);
            }
        }
    }

    void addName(bool project) {
        bool accepted = false;
        const auto name = QInputDialog::getText(this, project ? "Новый проект" : "Новый участник",
            project ? "Название" : "Имя", QLineEdit::Normal, {}, &accepted);
        if (!accepted) return;
        try {
            if (project) service_.addProject(name.trimmed().toStdString());
            else service_.addMember(name.trimmed().toStdString());
            refreshChoices();
        } catch (const std::exception& error) {
            QMessageBox::warning(this, "Taskboard", QString::fromUtf8(error.what()));
        }
    }

    void editTask(int row) {
        const auto& tasks = service_.workspace().tasks;
        const int id = table_.item(row, 0)->data(Qt::UserRole).toInt();
        const auto task = std::ranges::find(tasks, id, &board::Task::id);
        if (task == tasks.end()) return;
        editing_ = id;
        const auto& fields = task->details();
        title_.setText(QString::fromStdString(fields.title));
        deadline_.setText(displayDeadline(fields.deadline));
        project_.setCurrentIndex(project_.findData(fields.project));
        member_.setCurrentIndex(member_.findData(fields.member));
        priority_.setCurrentIndex(priority_.findData(QString::fromStdString(fields.priority)));
        status_.setCurrentIndex(status_.findData(QString::fromStdString(fields.status)));
        title_.setFocus();
    }

    void resetEditor() {
        editing_ = 0;
        title_.clear();
        deadline_.clear();
        member_.setCurrentIndex(0);
        priority_.setCurrentIndex(0);
        status_.setCurrentIndex(0);
    }

    void saveTask() {
        try {
            const auto deadlineText = deadline_.text().trimmed();
            const auto deadline = QDate::fromString(deadlineText, deadlineFormat);
            if (!deadlineText.isEmpty() && (!deadline.isValid() || deadline.toString(deadlineFormat) != deadlineText)) {
                throw std::invalid_argument("Укажи корректную дату в формате ДД-ММ-ГГГГ.");
            }
            service_.saveTask(editing_, {project_.currentData().toInt(), member_.currentData().toInt(),
                title_.text().trimmed().toStdString(), deadline.toString(Qt::ISODate).toStdString(),
                priority_.currentData().toString().toStdString(), status_.currentData().toString().toStdString()});
            resetEditor();
            refreshTable();
        } catch (const std::exception& error) {
            QMessageBox::warning(this, "Taskboard", QString::fromUtf8(error.what()));
        }
    }

    board::TaskService& service_;
    int editing_ = 0;
    QComboBox filter_, project_, member_, priority_, status_;
    QLineEdit title_, deadline_;
    QTableWidget table_{0, 6};
};

}

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    app.setStyle("Fusion");
    QPalette palette;
    palette.setColor(QPalette::Window, QColor("#232325"));
    palette.setColor(QPalette::WindowText, QColor("#f2efeb"));
    palette.setColor(QPalette::Base, QColor("#29292c"));
    palette.setColor(QPalette::AlternateBase, QColor("#303033"));
    palette.setColor(QPalette::Text, QColor("#f2efeb"));
    palette.setColor(QPalette::Button, QColor("#353538"));
    palette.setColor(QPalette::ButtonText, QColor("#f2efeb"));
    palette.setColor(QPalette::PlaceholderText, QColor("#aaa5a1"));
    palette.setColor(QPalette::Highlight, QColor("#594436"));
    palette.setColor(QPalette::HighlightedText, QColor("#fff4e8"));
    app.setPalette(palette);
    app.setStyleSheet(R"(
        QPushButton, QLineEdit {
            border: 1px solid #515155;
            border-radius: 5px;
            padding: 6px 9px;
        }
        QPushButton { background: #353538; }
        QPushButton:hover { background: #414145; }
        QPushButton:focus, QLineEdit:focus {
            border-color: #ffad66;
        }
        QPushButton#saveTask {
            background: #ffa55b;
            color: #241a13;
            border-color: #ffa55b;
            font-weight: bold;
        }
        QPushButton#saveTask:hover { background: #ffb777; }
        QPushButton#saveTask:focus { border-color: #fff4e8; }
        QPushButton#saveTask:pressed { background: #ec8c46; }
        QHeaderView::section {
            background: #353538;
            padding: 8px;
            border: none;
            border-bottom: 1px solid #515155;
            font-weight: bold;
        }
    )");
    const auto arguments = app.arguments();
    const auto path = arguments.size() > 1 ? arguments.at(1)
        : QDir(QCoreApplication::applicationDirPath()).filePath("data/workspace.txt");
    try {
        const std::filesystem::path workspacePath(path.toStdWString());
        board::FileStorage storage(workspacePath);
        if (!std::filesystem::exists(workspacePath)) {
            storage.save(demoWorkspace());
        }
        board::TaskService service(storage);
        TaskWindow window(service);
        window.show();
        return app.exec();
    } catch (const std::exception& error) {
        QMessageBox::critical(nullptr, "Taskboard", QString::fromUtf8(error.what()));
        return 1;
    }
}
