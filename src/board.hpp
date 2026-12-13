#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace board {

/// Проект или участник команды.
struct NamedItem {
    int id;
    std::string name;
};

/// Поля задачи. Проект и исполнитель задаются идентификаторами.
struct TaskDetails {
    int project;
    int member;
    std::string title;
    std::string deadline;
    std::string priority;
    std::string status;
};

/// Задача с проверенными полями.
class Task {
public:
    Task(int id, TaskDetails details);
    int id() const { return id_; }
    const TaskDetails& details() const { return details_; }

private:
    int id_;
    TaskDetails details_;
};

/// Проекты, участники и задачи.
struct Workspace {
    std::vector<NamedItem> projects;
    std::vector<NamedItem> members;
    std::vector<Task> tasks;
};

/// Интерфейс загрузки и сохранения данных.
class Storage {
public:
    virtual ~Storage() = default;
    virtual Workspace load() const = 0;
    virtual void save(const Workspace& workspace) = 0;
};

/// Хранит данные в локальном файле.
class FileStorage final : public Storage {
public:
    explicit FileStorage(std::filesystem::path path);
    Workspace load() const override;
    void save(const Workspace& workspace) override;

private:
    std::filesystem::path path_;
};

/// Управляет проектами, участниками и задачами.
class TaskService {
public:
    explicit TaskService(Storage& storage);
    const Workspace& workspace() const { return workspace_; }
    void addProject(std::string name);
    void addMember(std::string name);
    void saveTask(int id, TaskDetails details);

private:
    void addNamedItem(std::vector<NamedItem> Workspace::* collection, std::string name);
    void commit(Workspace next);
    Storage& storage_;
    Workspace workspace_;
};

}
