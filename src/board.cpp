#include "board.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <fstream>
#include <functional>
#include <iomanip>
#include <limits>
#include <stdexcept>
#include <utility>

namespace board {
namespace {

void validateName(const std::string& value) {
    if (value.size() > 480 || value.find_first_not_of(" \t\r\n") == std::string::npos ||
        value.find_first_of("\r\n") != std::string::npos || value.find('\0') != std::string::npos) {
        throw std::invalid_argument("Введите название или имя длиной до 120 символов.");
    }
}

bool validDate(const std::string& value) {
    if (value.empty()) return true;
    if (value.size() != 10 || value[4] != '-' || value[7] != '-') return false;
    const auto number = [&value](int start, int length) {
        int result = 0;
        const char* begin = value.data() + start;
        const auto parsed = std::from_chars(begin, begin + length, result);
        return parsed.ec == std::errc{} && parsed.ptr == begin + length && *begin != '-' ? result : -1;
    };
    const int year = number(0, 4);
    return year > 0 && std::chrono::year_month_day{
        std::chrono::year{year}, std::chrono::month{static_cast<unsigned>(number(5, 2))},
        std::chrono::day{static_cast<unsigned>(number(8, 2))}
    }.ok();
}

template<class Collection, class GetId>
int nextId(const Collection& entries, GetId getId) {
    int largest = 0;
    for (const auto& entry : entries) largest = std::max(largest, std::invoke(getId, entry));
    if (largest == std::numeric_limits<int>::max()) throw std::runtime_error("Исчерпан диапазон ID.");
    return largest + 1;
}

bool containsId(const std::vector<NamedItem>& entries, int id) {
    return std::ranges::any_of(entries, [id](const NamedItem& item) { return item.id == id; });
}

}

Task::Task(int id, TaskDetails details) : id_(id), details_(std::move(details)) {
    validateName(details_.title);
    if (!validDate(details_.deadline)) throw std::invalid_argument("Укажи корректную дату.");
    if (details_.priority != "low" && details_.priority != "normal" && details_.priority != "high")
        throw std::invalid_argument("Неизвестный приоритет.");
    if (details_.status != "todo" && details_.status != "doing" && details_.status != "done")
        throw std::invalid_argument("Неизвестный статус.");
}

FileStorage::FileStorage(std::filesystem::path path) : path_(std::move(path)) {}

Workspace FileStorage::load() const {
    Workspace workspace;
    if (!std::filesystem::exists(path_)) return workspace;
    std::ifstream input(path_, std::ios::binary);
    std::string header;
    if (!(input >> header) || header != "TASKBOARD1")
        throw std::runtime_error("Не удалось прочитать файл данных Taskboard.");
    char type;
    while (input >> type) {
        int id;
        if (type == 'P' || type == 'M') {
            std::string name;
            if (input >> id >> std::quoted(name)) {
                auto& collection = type == 'P' ? workspace.projects : workspace.members;
                if (id > 0 && !containsId(collection, id)) {
                    validateName(name);
                    collection.push_back({id, std::move(name)});
                    continue;
                }
            }
        } else if (type == 'T') {
            TaskDetails details{};
            if (input >> id >> details.project >> details.member >> std::quoted(details.title)
                      >> std::quoted(details.deadline) >> details.priority >> details.status &&
                id > 0 && !std::ranges::any_of(workspace.tasks,
                    [id](const Task& task) { return task.id() == id; }) &&
                containsId(workspace.projects, details.project) &&
                (details.member == 0 || containsId(workspace.members, details.member))) {
                workspace.tasks.emplace_back(id, std::move(details));
                continue;
            }
        }
        throw std::runtime_error("Повреждена запись в файле данных Taskboard.");
    }
    if (!input.eof() || input.bad()) throw std::runtime_error("Ошибка чтения файла данных.");
    return workspace;
}

void FileStorage::save(const Workspace& workspace) {
    if (path_.has_parent_path()) std::filesystem::create_directories(path_.parent_path());
    auto temporary = path_;
    temporary += ".tmp";
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    output << "TASKBOARD1\n";
    for (const auto& project : workspace.projects)
        output << "P " << project.id << ' ' << std::quoted(project.name) << '\n';
    for (const auto& member : workspace.members)
        output << "M " << member.id << ' ' << std::quoted(member.name) << '\n';
    for (const auto& task : workspace.tasks) {
        const auto& fields = task.details();
        output << "T " << task.id() << ' ' << fields.project << ' ' << fields.member << ' '
               << std::quoted(fields.title) << ' ' << std::quoted(fields.deadline) << ' '
               << fields.priority << ' ' << fields.status << '\n';
    }
    output.close();
    if (!output) throw std::runtime_error("Не удалось записать файл данных.");
    std::filesystem::rename(temporary, path_);
}

TaskService::TaskService(Storage& storage) : storage_(storage), workspace_(storage.load()) {}

void TaskService::addProject(std::string name) {
    addNamedItem(&Workspace::projects, std::move(name));
}

void TaskService::addMember(std::string name) {
    addNamedItem(&Workspace::members, std::move(name));
}

void TaskService::addNamedItem(std::vector<NamedItem> Workspace::* collection, std::string name) {
    validateName(name);
    auto next = workspace_;
    auto& entries = next.*collection;
    entries.push_back({nextId(entries, &NamedItem::id), std::move(name)});
    commit(std::move(next));
}

void TaskService::saveTask(int id, TaskDetails details) {
    if (!containsId(workspace_.projects, details.project))
        throw std::invalid_argument("Выбери существующий проект.");
    if (details.member != 0 && !containsId(workspace_.members, details.member))
        throw std::invalid_argument("Выбери существующего исполнителя.");
    auto next = workspace_;
    if (id == 0) {
        next.tasks.emplace_back(nextId(next.tasks, &Task::id), std::move(details));
    } else {
        const auto task = std::ranges::find(next.tasks, id, &Task::id);
        if (task == next.tasks.end()) throw std::invalid_argument("Задача не найдена.");
        *task = Task(id, std::move(details));
    }
    commit(std::move(next));
}

void TaskService::commit(Workspace next) {
    storage_.save(next);
    workspace_ = std::move(next);
}

}
