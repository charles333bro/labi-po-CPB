#include <iostream>
#include <thread>
#include <vector>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <mutex>
#include <cstdlib>
#include <string>
#include <windows.h>
#include <psapi.h>

#include "lockfree_stack.hpp"

using namespace std;

struct Position {
    double x;
    double y;
};

const int N = 10;
const double H = 4.0 / N;
const double EPS = 1e-9;
const int SEED = 12345;
const int READERS = 4;
const int TEST_MS = 10000;
const int SAMPLE_MS = 100;

double parabola(double x) {
    return -x * x + 4.0 * x;
}

void report_error(atomic<long long>& errors, mutex& io_mutex, const string& message) {
    long long number = errors.fetch_add(1) + 1;
    if (number <= 5) {
        lock_guard<mutex> lock(io_mutex);
        cout << "Ошибка: " << message << endl;
    }
}

void writer(LockFreeVersionedStack<Position>& stack, atomic<bool>& running,
            unsigned long long& versions) {
    while (running.load(memory_order_relaxed)) {
        Position top;
        if (!stack.peek(top)) {
            stack.push({0.0, 0.0});
            ++versions;
            continue;
        }

        int index = static_cast<int>(llround(top.x / H));
        if (index < N) {
            double x = 4.0 * (index + 1) / N;
            stack.push({x, parabola(x)});
            ++versions;
        } else {
            int k = rand() % 3 + 1;
            for (int i = 0; i < k; ++i) {
                if (!stack.pop()) {
                    break;
                }
                ++versions;
            }
        }
    }
}

void reader(int id, LockFreeVersionedStack<Position>& stack, atomic<bool>& running,
            array<unsigned long long, READERS>& read_count,
            atomic<long long>& errors, mutex& io_mutex) {
    while (running.load(memory_order_relaxed)) {
        LockFreeVersionedStack<Position>::NodePtr head = nullptr;
        if (!stack.subscribe(static_cast<unsigned int>(id), head)) {
            break;
        }

        bool ok = true;
        int count = 0;
        auto cur = head;
        while (cur != nullptr) {
            if (++count > N + 1) {
                report_error(errors, io_mutex, "в снимке больше N + 1 узлов");
                ok = false;
                break;
            }

            double x = cur->data.x;
            double y = cur->data.y;

            if (!isfinite(x) || !isfinite(y)) {
                report_error(errors, io_mutex, "координаты не конечные");
                ok = false;
                break;
            }
            if (x < -EPS || x > 4.0 + EPS || y < -EPS || y > 4.0 + EPS) {
                report_error(errors, io_mutex, "точка вне диапазона");
                ok = false;
                break;
            }
            if (fabs(y - parabola(x)) > EPS) {
                report_error(errors, io_mutex, "точка не лежит на параболе");
                ok = false;
                break;
            }
            if (cur->next != nullptr) {
                double step = x - cur->next->data.x;
                if (fabs(step - H) > EPS) {
                    report_error(errors, io_mutex, "нарушен шаг между соседними узлами");
                    ok = false;
                    break;
                }
            }

            cur = cur->next;
        }

        if (ok) {
            ++read_count[id];
        }
    }

    stack.unsubscribe(static_cast<unsigned int>(id));
}

int main() {
    SetConsoleOutputCP(65001);
    srand(SEED);

    cout << "Лаба 8. Lock-free стек" << endl;
    cout << "N = " << N << ", h = " << H << ", seed = " << SEED << endl;
    cout << "Время работы: " << TEST_MS / 1000 << " секунд" << endl;
    cout << "Потоков: 1 писатель, " << READERS << " читателя" << endl;

    LockFreeVersionedStack<Position> stack(READERS);
    atomic<bool> running(true);
    array<unsigned long long, READERS> read_count{};
    unsigned long long writer_versions = 0;
    atomic<long long> errors(0);
    mutex io_mutex;

    auto start = chrono::steady_clock::now();

    thread writer_thread(writer, ref(stack), ref(running), ref(writer_versions));
    vector<thread> reader_threads;
    reader_threads.reserve(READERS);
    for (int i = 0; i < READERS; ++i) {
        reader_threads.emplace_back(reader, i, ref(stack), ref(running),
                                    ref(read_count), ref(errors), ref(io_mutex));
    }

    double mem_sum = 0;
    int mem_cnt = 0;
    PROCESS_MEMORY_COUNTERS pmc;
    for (int i = 0; i < TEST_MS / SAMPLE_MS; ++i) {
        this_thread::sleep_for(chrono::milliseconds(SAMPLE_MS));
        if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
            mem_sum += pmc.WorkingSetSize / 1024.0 / 1024.0;
            mem_cnt++;
        }
    }

    running.store(false);
    stack.stop();

    writer_thread.join();
    for (auto& t : reader_threads) {
        t.join();
    }

    auto finish = chrono::steady_clock::now();
    chrono::duration<double> elapsed = finish - start;

    cout << "Время: " << elapsed.count() << " сек" << endl;
    cout << "Версий создал писатель: " << writer_versions << endl;
    cout << "Последняя версия стека: " << stack.last_version() << endl;
    for (int i = 0; i < READERS; ++i) {
        cout << "Читатель " << i + 1 << ": " << read_count[i] << " версий" << endl;
    }
    cout << "Средняя память: " << (mem_cnt ? mem_sum / mem_cnt : 0.0) << " МБ" << endl;
    cout << "Ошибок: " << errors.load() << endl;

    system("pause");
    return 0;
}
