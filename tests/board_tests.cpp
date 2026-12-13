#include "board.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {

class InMemoryStorage final : public board::Storage {
public:
    board::Workspace load() const override { return saved; }
    void save(const board::Workspace& workspace) override {
        if (failWrites) throw std::runtime_error("Simulated failure");
        saved = workspace;
    }
    board::Workspace saved;
    bool failWrites = false;
};

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

template<class Error, class Action>
void expectError(Action action) {
    try {
        action();
    } catch (const Error&) {
        return;
    }
    throw std::runtime_error("Expected an exception");
}

void testService() {
    InMemoryStorage storage;
    board::TaskService service(storage);
    service.addProject("Website");
    service.addMember("Anna");
    board::TaskDetails task{1, 1, "Publish", "2028-02-29", "high", "todo"};
    service.saveTask(0, task);
    check(service.workspace().tasks.at(0).id() == 1, "Task must get an ID");
    task.status = "done";
    service.saveTask(1, task);
    check(storage.saved.tasks.at(0).details().status == "done", "Status must be saved");

    task.member = 9;
    expectError<std::invalid_argument>([&] { service.saveTask(1, task); });
    task.member = 0;
    task.project = 9;
    expectError<std::invalid_argument>([&] { service.saveTask(1, task); });
    task.project = 1;
    task.deadline = "2027-02-29";
    expectError<std::invalid_argument>([&] { service.saveTask(1, task); });
    task.deadline = "2027-01-01";
    task.priority = "invalid";
    expectError<std::invalid_argument>([&] { service.saveTask(1, task); });
    task.priority = "normal";
    task.status = "invalid";
    expectError<std::invalid_argument>([&] { service.saveTask(1, task); });
    task.status = "doing";
    expectError<std::invalid_argument>([&] { service.saveTask(99, task); });
    expectError<std::invalid_argument>([&] { service.addProject("  "); });
    storage.failWrites = true;
    expectError<std::runtime_error>([&] { service.saveTask(1, task); });
    check(service.workspace().tasks.at(0).details().status == "done",
          "A failed write must preserve the previous state");
}

void testFileStorage() {
    const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto path = std::filesystem::temp_directory_path() /
        ("taskboard-test-" + std::to_string(suffix)) / "workspace.txt";
    board::FileStorage storage(path);
    {
        board::TaskService service(storage);
        check(service.workspace().tasks.empty(), "A missing file means an empty workspace");
        service.addProject("Design");
        service.addMember("Anna");
        service.saveTask(0, {1, 1, "Draft \"v1\"", "", "normal", "doing"});
    }
    {
        board::TaskService service(storage);
        const auto& state = service.workspace();
        check(state.projects.at(0).name == "Design", "Project must survive restart");
        check(state.members.at(0).name == "Anna", "Member must survive restart");
        check(state.tasks.at(0).details().title == "Draft \"v1\"", "Quoted title must round trip");
    }
    std::ofstream(path, std::ios::app) << "T 2 missing_fields\n";
    expectError<std::runtime_error>([&] { storage.load(); });
    std::filesystem::remove(path);
    std::filesystem::remove(path.parent_path());
}

}

int main() {
    try {
        testService();
        testFileStorage();
        std::cout << "All board checks passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
