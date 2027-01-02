// test_buildlog.cpp — 一括ビルドのログ解析を Qt Core だけで検証する
#include "BuildLog.h"

#include <QDebug>

#define CHECK(expr) do { if (!(expr)) { qCritical() << __LINE__ << #expr; return 1; } } while (false)

int main()
{
    BuildLog log;
    log.consume("\xEF\xBB\xBF== 環境の検出\r\n");
    CHECK(log.phase == "環境の検出");
    log.consume("== リポジトリの更新");
    log.consume("  clone OpenFDTD ...");
    CHECK(log.current == "clone OpenFDTD");
    log.consume("  pull OpenFDTD-X ...");
    CHECK(log.current == "pull OpenFDTD-X");
    log.consume("  OpenFDTD-X [feature/ui] 0b8aff3 日本語UI試験を修正");
    CHECK(log.current == "OpenFDTD-X [feature/ui] 0b8aff3");

    log.consume("== ビルド");
    CHECK(log.current.isEmpty());
    log.consume("  [OpenBPM/cuda-mpi] configure");
    CHECK(log.current == "[OpenBPM/cuda-mpi] configure");
    log.consume("  [bellhop] build (CUDA 版は時間がかかります)");
    log.consume("    [12/58] Building CXX object");
    CHECK(log.current == "[bellhop] build");

    const QString dir = R"(C:\作業 (新)\OpenFDTD-X\build\integration-123)";
    log.consume("== テスト (" + dir + ")");
    CHECK(log.phase == "テスト" && log.testDir == dir);
    log.consume("  [integration] bpm-gpu");
    CHECK(log.current == "[integration] bpm-gpu");
    log.consume("  [gui] CTest (ngspice / PEEC / MPI)");
    CHECK(log.current == "[gui] CTest");
    log.consume("  SKIP optional");
    log.consume("x [gui] ビルド失敗");
    CHECK(log.results.isEmpty());

    log.consume("== 結果");
    CHECK(log.phase == "結果" && log.current.isEmpty() && log.testDir == dir);
    log.consume("  SKIP OpenFDTD X/pull          未コミットの変更あり [main]\r");
    log.consume(R"(  OK   acoustics                C:\作業 (新)\OpenAcoustics\bin)");
    log.consume("  OK   acoustics                fdtd PASS");
    log.consume("  NG   gui/ctest                " + dir + "\\ctest.log");
    log.consume("  NG   tests                    更新・ビルド未完了のため実行中止");
    log.consume("  OK   gui");
    log.consume("");
    log.consume("GUI からカーネルを使うには");
    CHECK(log.results.size() == 6);
    CHECK(log.results[0].state == "SKIP" && log.results[0].target == "OpenFDTD X/pull");
    CHECK(log.results[0].note == "未コミットの変更あり [main]");
    CHECK(log.results[1].note == R"(C:\作業 (新)\OpenAcoustics\bin)");
    CHECK(log.results[1].target == "acoustics" && log.results[2].target == "acoustics");
    CHECK(log.results[2].state == "OK" && log.results[2].note == "fdtd PASS");
    CHECK(log.results[3].state == "NG" && log.results[3].target == "gui/ctest");
    CHECK(log.results[3].note == dir + "\\ctest.log");
    CHECK(log.results[4].state == "NG" && log.results[4].target == "tests");
    CHECK(log.results[5].note.isEmpty());
    return 0;
}
