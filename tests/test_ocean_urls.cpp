// test_ocean_urls.cpp — 海洋データの取得画面で、URL 欄に公式の配布ページが
// 選べて、最初はそのまま保存できる URL が入っていて、データセットを選び替えると追従すること (通信はしない)。
#include "tabs/OceanEnvironmentTab.h"

#include <QApplication>
#include <QComboBox>
#include <QLineEdit>
#include <QSet>
#include <QUrl>
#include <cstdio>

using namespace ofd;

namespace {
int g_failures = 0;
void check(bool ok, const char *what)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++g_failures;
}
} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
#ifndef OFD_USE_NETWORK
    std::printf("skipped: built without Qt Network\n");
    return 0;
#else
    OeDownloadManager dlg;
    auto *pick = dlg.findChild<QComboBox *>("oeUrlDataset");
    auto *url = dlg.findChild<QLineEdit *>("oeUrl");
    check(pick && url, "the dataset list and the URL field exist");
    if (!pick || !url) return 1;
    check(pick->currentIndex() == 0 && url->text().startsWith("https://coastwatch.pfeg.noaa.gov/erddap/griddap/ETOPO_2022"),
          "the field starts with an address that is data, not a page");
    check(pick->count() == 10, "every dataset that is distributed is listed");
    QSet<QString> seen;
    bool valid = true;
    for (int i = 0; i < pick->count(); ++i) {
        pick->setCurrentIndex(i);
        const QUrl u(url->text(), QUrl::StrictMode);
        valid = valid && u.isValid() && u.scheme() == "https"
                && !u.host().isEmpty();
        seen.insert(url->text());
    }
    check(valid, "every default is a valid https address");
    check(seen.size() == pick->count(), "each dataset has its own address");
    url->setText("https://example.org/mine.nc");
    emit pick->activated(pick->currentIndex());
    check(seen.contains(url->text()), "choosing it again restores the default");
    return g_failures;
#endif
}
