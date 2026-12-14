// Runs the C film model (DaviFilm_Film.h) over float triples: used by tests/test_filmsim.py
//   filmsim_cli neg  id proc amt contrast sat warmth mono      < lin.f32  > v.f32
//   filmsim_cli print id proc amt contrast pid lr lg lb pexpo pcon black roll flash psilver mono < v.f32 > out.f32
#include "dctl_compat.h"
#include "DaviFilm_Core.h"
#include "DaviFilm_Film.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
int main(int argc, char** argv) {
    if (argc < 2) return 2;
    std::vector<float> in;
    float buf[3];
    while (fread(buf, sizeof(float), 3, stdin) == 3) in.insert(in.end(), buf, buf + 3);
    auto A = [&](int i) { return (float)atof(argv[i]); };
    for (size_t i = 0; i < in.size(); i += 3) {
        float3 c = make_float3(in[i], in[i + 1], in[i + 2]), o;
        if (!strcmp(argv[1], "neg"))
            o = df_fs_negative(c, atoi(argv[2]), atoi(argv[3]), A(4), A(5), A(6), A(7), atoi(argv[8]));
        else
            o = df_fs_print(c, atoi(argv[2]), atoi(argv[3]), A(4), A(5), atoi(argv[6]), make_float3(A(7), A(8), A(9)),
                            A(10), A(11), A(12), A(13), A(14), A(15), atoi(argv[16]));
        fwrite(&o, sizeof(float), 3, stdout);
    }
    return 0;
}
