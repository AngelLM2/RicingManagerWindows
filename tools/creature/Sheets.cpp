// The pictures of plugins/examples/creature, drawn by the code that draws the animals of the mouse and the pets of
// the bar: for each animal and coat, four rows of eight (to the right, to the left, a jump, sitting), 84 px a side.
//
//   clang++ -std=c++23 -O2 -Iapps/bar/src -Ilibs/bar/include -Ilibs/domain/include -Ilibs/base/include \
//       -Ilibs/providers/include tools/creature/Sheets.cpp apps/bar/src/PetFriend.cpp libs/bar/src/BuddyArt.cpp \
//       -lz -o $OUT/sheets && $OUT/sheets plugins/examples/creature/art
#include "PetFriend.hpp"

#include <zlib.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

using namespace rmw;
using namespace rmw::barapp;

namespace
{

constexpr int kSide = 84;
constexpr int kAcross = 8;
constexpr int kDown = 4;
constexpr double kScale = 1.52;

void number(std::string& to, std::uint32_t value)
{
    for (int shift = 24; shift >= 0; shift -= 8)
    {
        to += static_cast<char>((value >> shift) & 0xFFU);
    }
}

void chunk(std::string& to, const std::string& name, const std::string& body)
{
    number(to, static_cast<std::uint32_t>(body.size()));
    const std::string named = name + body;
    to += named;
    number(to, static_cast<std::uint32_t>(crc32(0, reinterpret_cast<const Bytef*>(named.data()), static_cast<uInt>(named.size()))));
}

// Each row by the filter that leaves it the smallest.
std::string png(const std::vector<std::uint8_t>& rgba, int width, int height)
{
    const std::size_t stride = static_cast<std::size_t>(width) * 4;
    std::string rows;
    for (int y = 0; y < height; ++y)
    {
        std::array<std::string, 5> tries;
        std::array<long, 5> sums{};
        for (std::size_t x = 0; x < stride; ++x)
        {
            const auto at = [&](int up, std::size_t back) {
                return y < up || x < back ? 0 : static_cast<int>(rgba[(static_cast<std::size_t>(y - up) * stride) + x - back]);
            };
            const int a = at(0, 4);
            const int b = at(1, 0);
            const int c = y > 0 && x >= 4 ? at(1, 4) : 0;
            const int p = a + b - c;
            const int nearest = std::abs(p - a) <= std::abs(p - b) && std::abs(p - a) <= std::abs(p - c) ? a
                                : std::abs(p - b) <= std::abs(p - c)                                     ? b
                                                                                                         : c;
            const std::array<int, 5> guess = {0, a, b, (a + b) / 2, nearest};
            for (std::size_t f = 0; f < 5; ++f)
            {
                const auto left = static_cast<std::uint8_t>(at(0, 0) - guess[f]);
                tries[f] += static_cast<char>(left);
                sums[f] += std::abs(static_cast<int>(static_cast<std::int8_t>(left)));
            }
        }
        const auto best = static_cast<std::size_t>(std::ranges::min_element(sums) - sums.begin());
        rows += static_cast<char>(best);
        rows += tries[best];
    }
    uLongf size = compressBound(static_cast<uLong>(rows.size()));
    std::string packed(size, '\0');
    compress2(reinterpret_cast<Bytef*>(packed.data()), &size, reinterpret_cast<const Bytef*>(rows.data()), static_cast<uLong>(rows.size()), 9);
    packed.resize(size);
    std::string out = "\x89PNG\r\n\x1a\n";
    std::string head;
    number(head, static_cast<std::uint32_t>(width));
    number(head, static_cast<std::uint32_t>(height));
    head += std::string("\x08\x06\x00\x00\x00", 5);
    chunk(out, "IHDR", head);
    chunk(out, "IDAT", packed);
    chunk(out, "IEND", "");
    return out;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc != 2)
    {
        std::cerr << "where to?\n";
        return 2;
    }
    for (const char* kind : {"brasa", "broto", "faisca", "mare", "dog", "rabbit", "hamster"})
    {
        const auto animal = *friendOf(kind);
        for (const auto& coat : bar::buddy::coatsOf(animal))
        {
            constexpr int kWidth = kSide * kAcross;
            constexpr int kHeight = kSide * kDown;
            std::vector<std::uint8_t> sheet(static_cast<std::size_t>(kWidth) * kHeight * 4);
            for (int row = 0; row < kDown; ++row)
            {
                for (int i = 0; i < kAcross; ++i)
                {
                    const double part = static_cast<double>(i) / kAcross;
                    PetLook look;
                    look.doing = row < 2 ? PetDoing::Walk : row == 2 ? PetDoing::Loved : PetDoing::Sit;
                    look.left = row == 1;
                    look.since = row < 2 ? part / (std::string_view(kind) == "hamster" ? 2.6 : 1.9)
                                 : row == 2 ? 0.02 + (part * 0.6)
                                 : i == 5   ? 2.85 // its eyes shut
                                            : part * 2.0;
                    const auto drawn = drawFriend(animal, coat.id, look, kScale);
                    const int left = (drawn.width - kSide) / 2;
                    const int top = drawn.height - kSide;
                    for (int y = 0; y < kSide; ++y)
                    {
                        for (int x = 0; x < kSide; ++x)
                        {
                            const int fromX = x + left;
                            const int fromY = y + top;
                            if (fromX < 0 || fromY < 0 || fromX >= drawn.width || fromY >= drawn.height)
                            {
                                continue;
                            }
                            std::copy_n(&drawn.rgba[static_cast<std::size_t>((fromY * drawn.width) + fromX) * 4], 4,
                                        &sheet[static_cast<std::size_t>((((row * kSide) + y) * kWidth) + (i * kSide) + x) * 4]);
                        }
                    }
                }
            }
            const auto file = std::filesystem::path(argv[1]) / (std::string(kind) + "-" + std::string(coat.id) + ".png");
            const std::string bytes = png(sheet, kWidth, kHeight);
            std::ofstream(file, std::ios::binary) << bytes;
            std::cout << file.filename().string() << " " << bytes.size() / 1024 << " KB  " << coat.name << " / " << coat.nome << "\n";
        }
    }
    return 0;
}
