# lut_cache
Content-addressed CPU cache for 3D .cube LUTs. Single-threaded, load-time use.

    g++ -std=c++17 -Wall -Wextra test_lut_cache.cpp -o test_lut_cache && ./test_lut_cache

Strict parser: unknown keywords, malformed lines and empty domain ranges are rejected.
Not included: GPU upload, LUT sampling.
