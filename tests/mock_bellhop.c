/* mock_bellhop.c — 受信波形パネルのテスト用。BELLHOP の代わりに、2 本の到達を書く。
 *
 *   mock_bellhop <ケース名>
 *
 * .env の 2 行目 (周波数) と、受波器の深度・距離を読む。直接波の振幅は 1/r、2 本目は
 * 海面で反射した逆位相の波で、振幅を周波数に比例させて「周波数で変わる」ことを見えるように
 * する。深度が 13 m なら失敗、14 m なら到達なし、15 m なら終わらない。 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    char path[512], line[1024], prev[1024] = "";
    double freq = 0.0, depth = 0.0, range = 0.0, r;
    int n = 0;
    FILE *fp;
    if (argc < 2 || strlen(argv[argc - 1]) > 500) return 2;
    snprintf(path, sizeof path, "%s.env", argv[argc - 1]);
    fp = fopen(path, "r");
    if (fp == NULL) return 2;
    while (fgets(line, sizeof line, fp) != NULL) {
        if (++n == 2) freq = atof(line);
        if (strstr(prev, "! NRD") != NULL) depth = atof(line);
        if (strstr(prev, "! NR\n") != NULL) range = atof(line) * 1000.0;
        strcpy(prev, line);
    }
    fclose(fp);
    if (depth == 13.0) {
        printf("mock: cannot trace\n");
        return 1;
    }
    if (depth == 15.0)
        while (fgets(line, sizeof line, stdin) != NULL) { }
    r = range;
    snprintf(path, sizeof path, "%s.arr", argv[argc - 1]);
    fp = fopen(path, "w");
    if (fp == NULL) return 2;
    fprintf(fp, "'2D'\n%.9g\n1 10\n1 %.9g\n1 %.9g\n", freq, depth, range);
    if (depth == 14.0) {
        fprintf(fp, "0\n0\n");
    } else {
        fprintf(fp, "2\n2\n");
        fprintf(fp, "%.12g 0 %.12g 0 1.5 -2.5 0 0\n", 1.0 / r, r / 1500.0);
        fprintf(fp, "%.12g 180 %.12g 0 -3.5 4.5 1 0\n", 0.5 / r * freq / 1000.0, r / 1500.0 + 0.020);
    }
    fclose(fp);
    return 0;
}
