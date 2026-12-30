// test_worker.cpp — 計算のスレッドが、遅くなる CPU の状態を引き継がないこと (tabs/Worker.h)
#include "tabs/Worker.h"

#include <QCoreApplication>

#include <cstdio>

#if defined(__GNUC__) && defined(__x86_64__)
#include <cpuid.h>

namespace {
bool canRead()
{
    unsigned a, b, c, d;
    if (!__builtin_cpu_supports("avx") || !__get_cpuid_count(0xd, 1, &a, &b, &c, &d)) return false;
    return (a & 4) != 0;           // XGETBV で「使っている状態」を読める
}
bool dirty()
{
    unsigned a, d;
    __asm__ volatile("xgetbv" : "=a"(a), "=d"(d) : "c"(1));
    return (a & 4) != 0;           // AVX の上位の半分
}
void spoil() { __asm__ volatile("vcmpps $15, %%ymm9, %%ymm9, %%ymm9" : : : "xmm9"); }
} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (!canRead()) { std::printf("worker: the CPU cannot report the state, skipped\n"); return 0; }
    int failures = 0;
    const auto check = [&](bool ok, const char *what) {
        if (!ok) { ++failures; std::printf("FAIL %s\n", what); }
    };
    spoil();
    check(dirty(), "the test can leave the state behind");
    ofd::clearVectorState();
    check(!dirty(), "clearVectorState");
    bool plain = false, worker = true;
    spoil();
    QThread *a = QThread::create([&] { plain = dirty(); });
    spoil();
    a->start();
    a->wait();
    spoil();
    QThread *b = ofd::createWorker([&] { worker = dirty(); });
    spoil();
    b->start();
    b->wait();
    delete a;
    delete b;
    std::printf("worker: a plain thread %s the state, %d failures\n", plain ? "inherits" : "does not inherit", failures);
    check(!worker, "a worker starts clean");
    return failures ? 1 : 0;
}
#else
int main() { std::printf("worker: nothing to check on this platform\n"); return 0; }
#endif
