#include <iostream>
#include <thread>
#include <vector>
#include <atomic>
#include <chrono>
#include <cmath>
#include <mutex>
#include <cstdlib>
#include <windows.h>
#include <psapi.h>

using namespace std;

struct Position {
    double x;
    double y;
};

struct Node {
    Position data;
    Node* next;
};

const int N = 10;
const double H = 4.0 / N;
const double EPS = 1e-9;
const int SEED = 12345;

atomic<Node*> head(nullptr);
atomic<bool> running(true);

mutex m;
long long errors = 0;
long long versions = 0;
long long read_count[4];

vector<Node*> deleted; // удаленные узлы, чтобы читатели не видели freed-память

void push(Position p) {
    Node* node = new Node();
    node->data = p;
    Node* old = head.load();
    node->next = old;
    while (!head.compare_exchange_weak(old, node)) {
        node->next = old;
    }
    versions++;
}

bool pop(Position& out) {
    Node* old = head.load();
    while (old != nullptr && !head.compare_exchange_weak(old, old->next)) {
    }
    if (old == nullptr) return false;
    out = old->data;
    deleted.push_back(old);
    versions++;
    return true;
}

void writer() {
    while (running) {
        Node* top = head.load();
        if (top == nullptr) {
            push({0.0, 0.0});
        } else if (top->data.x < 4.0 - EPS) {
            double nx = top->data.x + H;
            push({nx, -nx * nx + 4.0 * nx});
        } else {
            int k = rand() % 3 + 1;
            for (int i = 0; i < k; i++) {
                Position tmp;
                if (!pop(tmp)) break;
            }
        }
    }
}

void reader(int id) {
    while (running) {
        Node* cur = head.load();
        while (cur != nullptr) {
            double x = cur->data.x;
            double y = cur->data.y;

            if (!std::isfinite(x) || !std::isfinite(y)) {
                m.lock();
                cout << "Ошибка: координаты не конечные" << endl;
                errors++;
                m.unlock();
                break;
            }
            if (x < -EPS || x > 4.0 + EPS || y < -EPS || y > 4.0 + EPS) {
                m.lock();
                cout << "Ошибка: точка вне диапазона x=" << x << " y=" << y << endl;
                errors++;
                m.unlock();
                break;
            }
            double fy = -x * x + 4.0 * x;
            if (fabs(y - fy) > EPS) {
                m.lock();
                cout << "Ошибка уравнения: x=" << x << " y=" << y << endl;
                errors++;
                m.unlock();
                break;
            }
            if (cur->next != nullptr) {
                double d = x - cur->next->data.x;
                if (fabs(d - H) > EPS) {
                    m.lock();
                    cout << "Ошибка шага: " << x << " " << cur->next->data.x << endl;
                    errors++;
                    m.unlock();
                    break;
                }
            }
            cur = cur->next;
        }
        m.lock();
        read_count[id]++;
        m.unlock();
    }
}

int main() {
    SetConsoleOutputCP(65001);
    srand(SEED);

    cout << "Лаба 8. Lock-free стек" << endl;
    cout << "N = " << N << ", h = " << H << ", seed = " << SEED << endl;
    cout << "Время работы: 10 секунд" << endl;

    auto start = chrono::steady_clock::now();

    thread wt(writer);
    vector<thread> readers;
    for (int i = 0; i < 4; i++) {
        readers.push_back(thread(reader, i));
    }

    double mem_sum = 0;
    int mem_cnt = 0;
    PROCESS_MEMORY_COUNTERS pmc;
    for (int i = 0; i < 100; i++) {
        this_thread::sleep_for(chrono::milliseconds(100));
        if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
            mem_sum += pmc.WorkingSetSize / 1024.0 / 1024.0;
            mem_cnt++;
        }
    }

    running = false;

    wt.join();
    for (auto& t : readers) t.join();

    for (Node* p : deleted) delete p;

    auto finish = chrono::steady_clock::now();
    chrono::duration<double> elapsed = finish - start;

    cout << "Время: " << elapsed.count() << " сек" << endl;
    cout << "Версий создал писатель: " << versions << endl;
    cout << "Читатель 1: " << read_count[0] << " версий" << endl;
    cout << "Читатель 2: " << read_count[1] << " версий" << endl;
    cout << "Читатель 3: " << read_count[2] << " версий" << endl;
    cout << "Читатель 4: " << read_count[3] << " версий" << endl;
    cout << "Средняя память: " << (mem_cnt ? mem_sum / mem_cnt : 0.0) << " МБ" << endl;
    cout << "Ошибок: " << errors << endl;

    system("pause");
    return 0;
}
