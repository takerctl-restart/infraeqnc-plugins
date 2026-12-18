// Native build of a demo wrapper (wasm/<name>.cpp), for checking that the .wasm and a normal
// C++ build of the same DSP give the same output.  Driven by check.mjs:
//
//   equiv-<name> <case.txt> <in.f32> <out.f32>
//
// case.txt: "sampleRate frames block channels" on the first line, then one "index value" per parameter.
// in.f32:   left, right, and for a sidechain (channels = 4) key left and key right (frames floats each).
// out.f32:  latency (one float), then left output, then right output.

#include PLUG_WRAPPER

#include <cstdio>
#include <fstream>
#include <vector>

int main (int argc, char** argv)
{
    if (argc != 4)
    {
        std::fprintf (stderr, "usage: %s case.txt in.f32 out.f32\n", argv[0]);
        return 2;
    }

    std::ifstream spec (argv[1]);
    double sampleRate = 0;
    int frames = 0, block = 0, channels = 0;
    if (! (spec >> sampleRate >> frames >> block >> channels) || frames <= 0 || block <= 0 || block > plug_max_block()
        || (channels != 2 && channels != 4))
    {
        std::fprintf (stderr, "bad case file\n");
        return 2;
    }

    plug_init (sampleRate);
    int index;
    float value;
    while (spec >> index >> value)
        plug_set (index, value);

#if PLUG_HAS_KEY
    plug_key (channels == 4 ? 1 : 0);
#else
    if (channels == 4) { std::fprintf (stderr, "this wrapper has no sidechain\n"); return 2; }
#endif

    std::vector<float> in ((size_t) frames * (size_t) channels), out ((size_t) frames * 2 + 1);
    std::ifstream inFile (argv[2], std::ios::binary);
    if (! inFile.read (reinterpret_cast<char*> (in.data()), (std::streamsize) (in.size() * sizeof (float))))
    {
        std::fprintf (stderr, "short input file\n");
        return 2;
    }

    for (int pos = 0; pos < frames; pos += block)
    {
        const int n = std::min (block, frames - pos);
        std::copy_n (in.data() + pos, n, plug_buffer (0));
        std::copy_n (in.data() + frames + pos, n, plug_buffer (1));
        if (channels == 4)
        {
            std::copy_n (in.data() + 2 * (size_t) frames + pos, n, plug_buffer (4));
            std::copy_n (in.data() + 3 * (size_t) frames + pos, n, plug_buffer (5));
        }
        plug_process (n);
        std::copy_n (plug_buffer (2), n, out.data() + 1 + pos);
        std::copy_n (plug_buffer (3), n, out.data() + 1 + frames + pos);
    }
    // After processing, as check.mjs reads the WebAssembly side: the settings reach the engine in plug_process
    out[0] = (float) plug_latency();

    std::ofstream outFile (argv[3], std::ios::binary);
    outFile.write (reinterpret_cast<const char*> (out.data()), (std::streamsize) (out.size() * sizeof (float)));
    return outFile ? 0 : 1;
}
