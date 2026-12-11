#include "../src/core/SbxImport.h"
#include <cstdio>
#include <fstream>
#include <iterator>
int main (int argc, char** argv)
{
    int ok = 0, fail = 0;
    for (int i = 1; i < argc; ++i)
    {
        std::ifstream f (argv[i], std::ios::binary);
        std::vector<uint8_t> d ((std::istreambuf_iterator<char> (f)), {});
        ct::Model m;
        const std::string e = ct::importShaperBox (d.data(), d.size(), m, argv[i]);
        if (e.empty()) { ++ok; if (argc == 2) { for (int k = 0; k < ct::kModules; ++k) if (m.mod[k].on) std::printf ("%s on lo %.2f hi %.2f pts %zu %zu %zu\n", ct::moduleName (k), m.mod[k].lowX, m.mod[k].highX, m.mod[k].band[0].sec[0].lfo.pts.size(), m.mod[k].band[1].sec[0].lfo.pts.size(), m.mod[k].band[2].sec[0].lfo.pts.size()); } }
        else { ++fail; if (fail < 8) std::printf ("FAIL %s: %s\n", argv[i], e.c_str()); }
        std::vector<uint8_t> blob; ct::saveModel (m, blob); ct::Model r; if (e.empty() && ! ct::loadModel (blob.data(), blob.size(), r)) std::printf ("ROUNDTRIP FAIL %s\n", argv[i]);
    }
    std::printf ("ok %d fail %d\n", ok, fail);
}
