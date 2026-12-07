#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>

namespace spectrum {

constexpr int N = 512;
constexpr double pi = 3.14159265358979323846;
using Buffer = std::array<std::complex<double>, N>;

inline void fft(Buffer & data)
{
    for (int i = 1, j = 0; i < N; ++i)
    {
        int bit = N / 2;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap(data[i], data[j]);
    }

    for (int length = 2; length <= N; length *= 2)
    {
        const auto step = std::polar(1.0, -2 * pi / length);
        for (int i = 0; i < N; i += length)
        {
            std::complex<double> phase(1);
            for (int j = 0; j < length / 2; ++j)
            {
                const auto a = data[i + j];
                const auto b = data[i + j + length / 2] * phase;
                data[i + j] = a + b;
                data[i + j + length / 2] = a - b;
                phase *= step;
            }
        }
    }
}

inline double occupancy(const float * pcm, int channels, int channel,
                        double threshold)
{
    Buffer data {};
    double mean = 0;
    for (int i = 0; i < N; ++i)
        mean += pcm[i * channels + channel];
    mean /= N;

    for (int i = 0; i < N; ++i)
    {
        const double window = 0.5 - 0.5 * std::cos(2 * pi * i / N);
        data[i] = (pcm[i * channels + channel] - mean) * window;
    }
    fft(data);

    // Band edges are FFT bins, so their frequencies depend on the sample rate.
    constexpr int edges[] = {1, 2, 3, 4, 5, 7, 10, 14, 20, 28,
                             40, 56, 79, 112, 158, 224, 257};
    constexpr int bands = 16;
    double total = 0;
    for (int band = 0; band < bands; ++band)
    {
        double power = 0;
        for (int k = edges[band]; k < edges[band + 1]; ++k)
            power += std::norm(data[k]) * (k == N / 2 ? 1 : 2);

        const double rms = std::sqrt(power / (N * N * 0.375));
        const double db = 20 * std::log10(std::max(rms, 1e-12));
        total += std::clamp((db - threshold) / (-18.0 - threshold), 0.0, 1.0);
    }
    return total / bands;
}

} // namespace spectrum
