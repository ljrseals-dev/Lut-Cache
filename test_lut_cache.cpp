#undef NDEBUG
#include "lut_cache.hpp"
#include <cassert>
#include <filesystem>
#include <iostream>

using namespace ue::lut;
namespace fs = std::filesystem;

static const fs::path dir = fs::temp_directory_path() / "lut_cache_test";

static std::string cube(const std::string& name, const std::string& header = "",
                        float offset = 0.f, int n = 17) {
    const std::string path = (dir / name).string();
    std::ofstream f(path);
    f << "LUT_3D_SIZE " << n << "\n" << header;
    for (int b = 0; b < n; ++b)
        for (int g = 0; g < n; ++g)
            for (int r = 0; r < n; ++r)
                f << float(r)/(n-1) + offset << ' ' << float(g)/(n-1) + offset << ' '
                  << float(b)/(n-1) + offset << '\n';
    return path;
}

int main() {
    fs::create_directories(dir);
    assert(detail::sha256_hex("abc") ==
           "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");

    LutCache c;
    const auto p = cube("a.cube", "TITLE \"test\"\n");
    const LutData* a = c.load_or_get(p, 17);
    assert(a && a->size == 17 && c.size() == 1);
    assert(c.load_or_get(p) == a && c.size() == 1);
    assert(c.load_or_get(p, 33) == nullptr && c.size() == 1);
    assert(!c.gpu_handle(*a));

    const LutData* t = c.load_or_get(p, 17, InterpMode::Tetrahedral);
    assert(t && t != a && t->interp == InterpMode::Tetrahedral);

    const auto copy = (dir / "copy.cube").string();
    fs::copy_file(p, copy, fs::copy_options::overwrite_existing);
    assert(c.load_or_get(copy) == a);

    cube("a.cube", "TITLE \"test\"\n", 0.1f);
    const LutData* edited = c.load_or_get(p, 17);
    assert(edited && edited != a);

    const LutData* d = c.load_or_get(cube("d.cube", "    DOMAIN_MAX 2 2 2\n"));
    assert(d && d->domain_max[0] == 2.0f);

    for (const char* bad : {"DOMAIN_MAX two 2 2\n", "DOMAIN_MAX 2 2\n",
                            "DOMAIN_MAX 2 2 2 2\n", "DOMAIN_MAX 0 1 1\n",
                            "DOMAIN_MIN 1 0 0\n", "0 0 0 junk\n", "0 0 0\n"})
        assert(c.load_or_get(cube("bad.cube", bad)) == nullptr);

    assert(c.load_or_get((dir / "missing.cube").string()) == nullptr);
    fs::remove_all(dir);
    std::cout << "All tests passed.\n";
}
