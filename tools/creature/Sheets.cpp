// The pictures of plugins/examples/creature, drawn by the code that draws the animals of the mouse and the pets of
// the bar: for each animal and coat, without
// and with a collar, four rows of eight (to the right, to the left, a jump, sitting), 84 px a side.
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
#include <map>
#include <string>
#include <utility>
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

// The 256 colors that say it best (median cut, over what is seen: a color times how much of it there is).
struct Box
{
    std::vector<std::uint32_t> of; // places in the list of colors
};
using Rgba = std::array<int, 4>;

std::string png(const std::vector<std::uint8_t>& rgba, int width, int height)
{
    std::map<std::uint32_t, int> many;
    for (std::size_t i = 0; i < rgba.size(); i += 4)
    {
        const std::uint32_t a = rgba[i + 3];
        const std::uint32_t key = a == 0 ? 0U : (std::uint32_t{rgba[i]} << 24U) | (std::uint32_t{rgba[i + 1]} << 16U) | (std::uint32_t{rgba[i + 2]} << 8U) | a;
        ++many[key];
    }
    std::vector<std::pair<Rgba, int>> colors;
    std::vector<std::uint32_t> keys;
    for (const auto& [key, count] : many)
    {
        colors.push_back({{static_cast<int>(key >> 24U), static_cast<int>((key >> 16U) & 255U), static_cast<int>((key >> 8U) & 255U), static_cast<int>(key & 255U)}, count});
        keys.push_back(key);
    }
    std::vector<Box> boxes(1);
    for (std::uint32_t i = 0; i < colors.size(); ++i)
    {
        boxes[0].of.push_back(i);
    }
    const auto seen = [&](std::uint32_t i, int channel) {
        const Rgba& c = colors[i].first;
        return channel == 3 ? c[3] : c[static_cast<std::size_t>(channel)] * c[3] / 255;
    };
    while (boxes.size() < 256)
    {
        std::size_t best = boxes.size();
        int axis = 0;
        double most = 0.0;
        for (std::size_t b = 0; b < boxes.size(); ++b)
        {
            for (int channel = 0; channel < 4 && boxes[b].of.size() > 1; ++channel)
            {
                int least = 255;
                int top = 0;
                double weight = 0.0;
                for (const std::uint32_t i : boxes[b].of)
                {
                    least = std::min(least, seen(i, channel));
                    top = std::max(top, seen(i, channel));
                    weight += colors[i].second;
                }
                const double want = (top - least) * std::pow(weight, 0.35);
                if (want > most)
                {
                    most = want;
                    best = b;
                    axis = channel;
                }
            }
        }
        if (best == boxes.size())
        {
            break;
        }
        auto& of = boxes[best].of;
        std::ranges::sort(of, {}, [&](std::uint32_t i) { return seen(i, axis); });
        const auto half = static_cast<std::ptrdiff_t>(of.size() / 2);
        Box other{{of.begin() + half, of.end()}};
        of.erase(of.begin() + half, of.end());
        boxes.push_back(std::move(other));
    }
    std::map<std::uint32_t, std::uint8_t> place;
    std::string palette;
    std::string clear;
    for (std::size_t b = 0; b < boxes.size(); ++b)
    {
        std::array<double, 4> sum{};
        double weight = 0.0;
        for (const std::uint32_t i : boxes[b].of)
        {
            const auto& [c, count] = colors[i];
            const double much = count * std::max(c[3], 1);
            for (std::size_t k = 0; k < 3; ++k)
            {
                sum[k] += c[k] * much;
            }
            sum[3] += static_cast<double>(c[3]) * count;
            weight += much;
            place[keys[i]] = static_cast<std::uint8_t>(b);
        }
        double count = 0.0;
        for (const std::uint32_t i : boxes[b].of)
        {
            count += colors[i].second;
        }
        for (std::size_t k = 0; k < 3; ++k)
        {
            palette += static_cast<char>(static_cast<std::uint8_t>(std::lround(sum[k] / weight)));
        }
        clear += static_cast<char>(static_cast<std::uint8_t>(std::lround(sum[3] / count)));
    }
    std::string rows;
    for (int y = 0; y < height; ++y)
    {
        rows += '\0';
        for (int x = 0; x < width; ++x)
        {
            const std::size_t i = static_cast<std::size_t>((y * width) + x) * 4;
            const std::uint32_t a = rgba[i + 3];
            rows += static_cast<char>(place[a == 0 ? 0U : (std::uint32_t{rgba[i]} << 24U) | (std::uint32_t{rgba[i + 1]} << 16U) | (std::uint32_t{rgba[i + 2]} << 8U) | a]);
        }
    }
    uLongf size = compressBound(static_cast<uLong>(rows.size()));
    std::string packed(size, '\0');
    compress2(reinterpret_cast<Bytef*>(packed.data()), &size, reinterpret_cast<const Bytef*>(rows.data()), static_cast<uLong>(rows.size()), 9);
    packed.resize(size);
    std::string out = "\x89PNG\r\n\x1a\n";
    std::string head;
    number(head, static_cast<std::uint32_t>(width));
    number(head, static_cast<std::uint32_t>(height));
    head += std::string("\x08\x03\x00\x00\x00", 5);
    chunk(out, "IHDR", head);
    chunk(out, "PLTE", palette);
    chunk(out, "tRNS", clear);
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
        for (const bool collar : {false, true})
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
                    look.stage = collar ? 2 : 0;
                    look.doing = row < 2 ? PetDoing::Walk : row == 2 ? PetDoing::Loved : PetDoing::Sit;
                    look.left = row == 1;
                    look.since = row < 2 ? part / (std::string_view(kind) == "hamster" ? 2.6 : 1.9)
                                 : row == 2 ? 0.02 + (part * 0.6)
                                 : i == 5   ? 2.85 // its eyes shut
                                            : part * 2.0;
                    const auto drawn = drawFriend(animal, coat.id, look, kScale * (collar ? 1.0 : 1.0 / 0.76)); // (the piece of the bar makes a cub smaller)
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
            const auto file = std::filesystem::path(argv[1]) / (std::string(kind) + "-" + std::string(coat.id) + (collar ? "-collar" : "") + ".png");
            const std::string bytes = png(sheet, kWidth, kHeight);
            std::ofstream(file, std::ios::binary) << bytes;
            std::cout << file.filename().string() << " " << bytes.size() / 1024 << " KB  " << coat.name << " / " << coat.nome << "\n";
        }
    }
    return 0;
}
