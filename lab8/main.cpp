#include <iostream>
#include <atomic>
#include <thread>
#include <vector>
#include <random>
#include <chrono>
#include <cmath>
#include <windows.h>
#include <mutex>

using namespace std;

struct Position {
    double x;
    double y;
};

struct Node {
    Position data;
    Node* next;
};

atomic<Node*> head(nullptr);
atomic<bool> running(true);
mutex print_mutex;

void push(Position p) {
    Node* new_node = new Node();
    new_node->data = p;
    Node* old_head = head.load();
    while (!head.compare_exchange_weak(old_head, new_node)) {
        new_node->next = old_head;
    }
}

bool pop(Position& p) {
    Node* old_head = head.load();
    while (old_head != nullptr && !head.compare_exchange_weak(old_head, old_head->next)) {
       
    }
    if (old_head == nullptr) {
        return false;
    }
    p = old_head->data;
    delete old_head;
    return true;
}

void writer(int duration_ms) {
    auto start = chrono::steady_clock::now();
    int N = rand() % 10 + 1;
    double h = 4.0 / N;

    while (chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now() - start).count() < duration_ms) {
        for (int i = 0; i <= N; ++i) {
            double x = i * h;
            double y = -x * x + 4 * x;
            push({x, y});
        }


        int add_count = rand() % 5 + 1;
        for (int i = 0; i < add_count; i++) push({0.0, 0.0});
        for (int i = 0; i < add_count; i++) {
            Position temp;
            pop(temp);
        }


        add_count = rand() % 5 + 1;
        for (int i = 0; i < add_count; i++) push({4.0, 0.0});
        for (int i = 0; i < add_count; i++) {
            Position temp;
            pop(temp);
        }
        
        this_thread::yield();
    }
}

void reader() {
    while (running) {
        Position p;
        if (pop(p)) {
            double expected_y = -p.x * p.x + 4 * p.x;
            if (abs(p.y - expected_y) > 1e-7) {
                print_mutex.lock();
                cout << "ОШИБКА: Точка не на параболе! x=" << p.x << " y=" << p.y << endl;
                print_mutex.unlock();
            }
        } else {
            this_thread::yield(); 
        }
    }
}

int main() {
    SetConsoleOutputCP(65001);
    srand(time(0));

    cout << "Запуск теста Lock-free стека..." << endl;
    cout << "Время работы: 5 секунд." << endl;

    auto start_time = chrono::steady_clock::now();

    thread t_writer(writer, 5000); 
    vector<thread> readers;
    for (int i = 0; i < 4; ++i) {
        readers.push_back(thread(reader));
    }

    t_writer.join();
    running = false; 

    for (auto& t : readers) {
        t.join();
    }

    auto end_time = chrono::steady_clock::now();
    chrono::duration<double> elapsed = end_time - start_time;

    cout << "\nТест завершен!" << endl;
    cout << "Общее время выполнения: " << elapsed.count() << " сек." << endl;
    cout << "Ошибок не обнаружено (если выше не было текста про ошибки)." << endl;

    system("pause");
    return 0;
}