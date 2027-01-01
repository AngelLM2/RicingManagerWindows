// What rmw-files thinks with: order, choosing, the grid, paths, names, dropping.
#include "rmw/files/Model.hpp"

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace
{

using namespace rmw::files;

Entry file(std::wstring name, std::uint64_t size = 1, std::uint64_t modified = 1)
{
    return {.name = std::move(name), .under = {}, .size = size, .modified = modified};
}

Entry folder(std::wstring name)
{
    return {.name = std::move(name), .under = {}, .folder = true};
}

std::wstring namesOf(const std::vector<Entry>& entries)
{
    std::wstring all;
    for (const auto& entry : entries)
    {
        all += entry.name + L"|";
    }
    return all;
}

using Indices = std::vector<std::size_t>;

TEST(FilesOrder, NumbersCountAndAccentsDoNot)
{
    EXPECT_LT(compareNames(L"photo 2.png", L"photo 10.png"), 0);
    EXPECT_LT(compareNames(L"photo 002", L"photo 3"), 0);
    EXPECT_EQ(compareNames(L"ÁRVORE", L"arvore"), 0);
    EXPECT_LT(compareNames(L"água", L"bola"), 0);
    EXPECT_LT(compareNames(L"_notes", L"1"), 0);
    EXPECT_LT(compareNames(L"9 lives", L"a"), 0);
    EXPECT_LT(compareNames(L"a", L"a b"), 0);
}

TEST(FilesOrder, EveryAccentedLetterHasItsPlainOne)
{
    EXPECT_EQ(folded(L"ÀÉÎÕÜÇÑ àéîõüçñ"), L"aeioucn aeioucn");
    EXPECT_EQ(folded(L"\u0160\u017D\u0141\u0118\u0150\u016E\u0178"), L"szleouy"); // SZLEOUY with their marks
    EXPECT_EQ(folded(L"e\u0301"), L"e");                                          // the accent apart
    EXPECT_EQ(folded(L"\u0414\u0416"), L"\u0434\u0436");
    EXPECT_EQ(folded(L"\u65E5\u672C"), L"\u65E5\u672C");
}

TEST(FilesOrder, FoldersStayFirst)
{
    std::vector<Entry> entries{file(L"b.txt", 5, 30), folder(L"zoo"), file(L"a10.png", 9, 10),
                               file(L"a2.png", 9, 20), folder(L"Arte")};
    arrange(entries, SortBy::Name, false);
    EXPECT_EQ(namesOf(entries), L"Arte|zoo|a2.png|a10.png|b.txt|");
    arrange(entries, SortBy::Name, true);
    EXPECT_EQ(namesOf(entries), L"zoo|Arte|b.txt|a10.png|a2.png|");
    arrange(entries, SortBy::Date, true);
    EXPECT_EQ(namesOf(entries), L"Arte|zoo|b.txt|a2.png|a10.png|");
    arrange(entries, SortBy::Size, true); // the same size: by name
    EXPECT_EQ(namesOf(entries), L"Arte|zoo|a2.png|a10.png|b.txt|");
    arrange(entries, SortBy::Kind, false);
    EXPECT_EQ(namesOf(entries), L"Arte|zoo|a2.png|a10.png|b.txt|");
}

TEST(FilesOrder, FiltersByWordsOrByPattern)
{
    EXPECT_TRUE(Filter(L"").empty());
    EXPECT_TRUE(Filter(L"   ").empty());
    EXPECT_TRUE(Filter(L"ferias praia").matches(L"Praia nas FÉRIAS.jpg"));
    EXPECT_FALSE(Filter(L"ferias neve").matches(L"Praia nas férias.jpg"));
    EXPECT_TRUE(Filter(L"*.png").matches(L"Foto.PNG"));
    EXPECT_FALSE(Filter(L"*.png").matches(L"Foto.png.txt"));
    EXPECT_TRUE(Filter(L" foto?.p* ").matches(L"foto1.png"));
    EXPECT_TRUE(Filter(L"**").matches(L"x"));
}

TEST(FilesOrder, TypingJumpsAndGoesAround)
{
    const std::vector<Entry> entries{file(L"alfa"), file(L"beta"), file(L"bravo"), file(L"Ótimo")};
    EXPECT_EQ(jumpTo(entries, L"b", 0), 1U);
    EXPECT_EQ(jumpTo(entries, L"b", 2), 2U);
    EXPECT_EQ(jumpTo(entries, L"b", 3), 1U);
    EXPECT_EQ(jumpTo(entries, L"o", 0), 3U);
    EXPECT_EQ(jumpTo(entries, L"x", 0), std::nullopt);
    EXPECT_EQ(jumpTo({}, L"x", 0), std::nullopt);
}

TEST(FilesOrder, KnowsKinds)
{
    EXPECT_EQ(kindOf(L"a.JPG", false), Kind::Picture);
    EXPECT_EQ(kindOf(L"a.jpg", true), Kind::Folder);
    EXPECT_EQ(kindOf(L"setup.exe", false), Kind::Program);
    EXPECT_EQ(kindOf(L".gitignore", false), Kind::Other);
    EXPECT_EQ(extensionOf(L".gitignore"), L"");
    EXPECT_EQ(extensionOf(L"a."), L"");
    EXPECT_EQ(extensionOf(L"a.tar.GZ"), L".gz");
}

TEST(FilesSelection, ClicksWithCtrlAndShift)
{
    Selection chosen;
    chosen.reset(10);
    chosen.click(2, false, false);
    chosen.click(5, false, true);
    EXPECT_EQ(chosen.all(), (Indices{2, 3, 4, 5}));
    chosen.click(1, false, true); // from where it started
    EXPECT_EQ(chosen.all(), (Indices{1, 2}));
    chosen.click(8, true, false);
    EXPECT_EQ(chosen.all(), (Indices{1, 2, 8}));
    chosen.click(8, true, false);
    EXPECT_EQ(chosen.count(), 2U);
    chosen.click(40, false, false);
    EXPECT_EQ(chosen.count(), 2U);
    chosen.chooseAll();
    EXPECT_EQ(chosen.count(), 10U);
    chosen.clear();
    EXPECT_EQ(chosen.count(), 0U);
    EXPECT_EQ(chosen.current(), 8U);
}

TEST(FilesSelection, KeysMoveIt)
{
    Selection chosen;
    chosen.reset(6);
    chosen.move(1, false, false);
    chosen.move(3, false, true);
    EXPECT_EQ(chosen.all(), (Indices{1, 2, 3}));
    chosen.move(5, true, false);
    EXPECT_EQ(chosen.count(), 3U);
    EXPECT_EQ(chosen.current(), 5U);
}

TEST(FilesSelection, TheBandAddsToWhatWasThere)
{
    Selection chosen;
    chosen.reset(6);
    chosen.click(0, false, false);
    chosen.startBand(true);
    chosen.band({0, 1, 2});
    EXPECT_EQ(chosen.all(), (Indices{1, 2}));
    chosen.band({1});
    EXPECT_EQ(chosen.all(), (Indices{0, 1}));
    chosen.startBand(false);
    chosen.band({});
    EXPECT_EQ(chosen.count(), 0U);
    chosen.reset(3); // the folder changed while it was out
    chosen.band({1});
    EXPECT_EQ(chosen.count(), 0U);
}

TEST(FilesCells, FindsWhatIsUnderThePointer)
{
    const Cells cells{
        .count = 10, .columns = 4, .left = 10, .top = 10, .width = 100, .height = 120, .gap = 10};
    EXPECT_EQ(cells.total(), 20 + 3 * 120 - 10);
    EXPECT_EQ(cells.hit(15, 15), 0U);
    EXPECT_EQ(cells.hit(105, 15), std::nullopt); // between two
    EXPECT_EQ(cells.hit(115, 135), 5U);
    EXPECT_EQ(cells.hit(315, 255), std::nullopt); // the last row has two
    EXPECT_EQ(cells.hit(450, 15), std::nullopt);
    EXPECT_EQ(cells.covered({.x = 60, .y = 60, .width = 100, .height = 100}), (Indices{0, 1, 4, 5}));
    EXPECT_EQ(cells.covered({.x = 0, .y = 0, .width = 5, .height = 5}), Indices{});
    EXPECT_EQ(Cells{}.covered({.x = 0, .y = 0, .width = 5, .height = 5}), Indices{});
}

TEST(FilesCells, ShowsOnlyWhatIsInView)
{
    const Cells cells{
        .count = 10'000, .columns = 5, .left = 0, .top = 0, .width = 100, .height = 100, .gap = 0};
    const auto [first, count] = cells.shown(50'000, 600);
    EXPECT_EQ(first, 499U * 5);
    EXPECT_EQ(count, 9U * 5);
    EXPECT_EQ(cells.shown(1e9F, 600), (std::pair<std::size_t, std::size_t>{9'999, 1}));
    EXPECT_EQ(Cells{}.shown(0, 600), (std::pair<std::size_t, std::size_t>{0, 0}));
    EXPECT_EQ(cells.reveal(0, 500, 600), 0);
    EXPECT_EQ(cells.reveal(5 * 9, 0, 600), 400);
    EXPECT_EQ(cells.reveal(5 * 3, 100, 600), 100);
}

TEST(FilesCells, ArrowsStayInside)
{
    const Cells cells{.count = 10, .columns = 4, .left = 0, .top = 0, .width = 100, .height = 100, .gap = 0};
    EXPECT_EQ(stepped(cells, std::nullopt, Step::Down, 2), 0U);
    EXPECT_EQ(stepped(cells, 0, Step::Left, 2), 0U);
    EXPECT_EQ(stepped(cells, 1, Step::Down, 2), 5U);
    EXPECT_EQ(stepped(cells, 7, Step::Down, 2), 9U); // nothing right under it: the last
    EXPECT_EQ(stepped(cells, 9, Step::Down, 2), 9U);
    EXPECT_EQ(stepped(cells, 2, Step::Up, 2), 2U);
    EXPECT_EQ(stepped(cells, 9, Step::PageUp, 5), 1U);
    EXPECT_EQ(stepped(cells, 3, Step::Last, 5), 9U);
    EXPECT_EQ(stepped(Cells{}, 3, Step::Last, 5), 0U);
}

TEST(FilesPaths, TakesOnlyPlainOnes)
{
    EXPECT_EQ(plainPath(L"C:\\Users\\Ana\\"), L"C:\\Users\\Ana");
    EXPECT_EQ(plainPath(L"  \"c:/Users/./Ana/../Bia\" "), L"c:\\Users\\Bia");
    EXPECT_EQ(plainPath(L"D:"), L"D:\\");
    EXPECT_EQ(plainPath(L"C:\\..\\..\\x"), L"C:\\x");
    EXPECT_EQ(plainPath(L"\\\\server\\share\\a\\"), L"\\\\server\\share\\a");
    for (const auto* bad :
         {L"", L"Users", L"..\\a", L"C:a", L"\\\\?\\C:\\a", L"\\\\.\\PhysicalDrive0", L"\\\\server",
          L"shell:AppsFolder", L"https://x.y/z", L"C:\\a.txt:stream", L"C:\\a|b", L"C:\\a\nb", L"\\a"})
    {
        EXPECT_EQ(plainPath(bad), std::nullopt);
    }
}

TEST(FilesPaths, BreaksThemIntoCrumbs)
{
    EXPECT_EQ(crumbsOf(L"C:\\Users\\Ana"),
              (std::vector<Crumb>{{L"C:", L"C:\\"}, {L"Users", L"C:\\Users"}, {L"Ana", L"C:\\Users\\Ana"}}));
    EXPECT_EQ(crumbsOf(L"\\\\pc\\fotos\\a"),
              (std::vector<Crumb>{{L"\\\\pc\\fotos", L"\\\\pc\\fotos"}, {L"a", L"\\\\pc\\fotos\\a"}}));
    EXPECT_EQ(parentOf(L"C:\\Users"), L"C:\\");
    EXPECT_EQ(parentOf(L"C:\\"), std::nullopt);
    EXPECT_EQ(nameOf(L"C:\\Users\\Ana"), L"Ana");
    EXPECT_EQ(nameOf(L"C:\\"), L"C:");
    EXPECT_EQ(joined(L"C:\\", L"a"), L"C:\\a");
    EXPECT_TRUE(samePath(L"c:\\USERS\\", L"C:\\Users"));
    EXPECT_FALSE(samePath(L"C:\\avo", L"C:\\avó"));
    EXPECT_TRUE(isInside(L"C:\\a\\b", L"c:\\A"));
    EXPECT_FALSE(isInside(L"C:\\ab", L"C:\\a"));
    EXPECT_EQ(volumeOf(L"D:\\a"), L"d:");
}

TEST(FilesPaths, GoesBackAndForward)
{
    Trail trail;
    trail.go(L"C:\\a");
    trail.go(L"C:\\A"); // the same place
    trail.go(L"C:\\b");
    EXPECT_TRUE(trail.back());
    EXPECT_EQ(trail.here(), L"C:\\a");
    EXPECT_TRUE(trail.back());
    EXPECT_EQ(trail.here(), L"");
    EXPECT_FALSE(trail.back());
    EXPECT_TRUE(trail.forward());
    trail.go(L"C:\\c");
    EXPECT_FALSE(trail.canForward());
}

TEST(FilesNames, SaysWhatIsWrong)
{
    EXPECT_EQ(nameProblem(L"Notas.txt"), NameProblem::None);
    EXPECT_EQ(nameProblem(L"  "), NameProblem::Empty);
    EXPECT_EQ(nameProblem(L"a/b"), NameProblem::Character);
    EXPECT_EQ(nameProblem(L"nul.txt"), NameProblem::Reserved);
    EXPECT_EQ(nameProblem(L"Com1"), NameProblem::Reserved);
    EXPECT_EQ(nameProblem(L"comum"), NameProblem::None);
    EXPECT_EQ(nameProblem(L"a."), NameProblem::Ending);
    EXPECT_EQ(nameProblem(std::wstring(300, L'a')), NameProblem::Long);
    EXPECT_EQ(stemLength(L"foto.png", false), 4U);
    EXPECT_EQ(stemLength(L"v1.0", true), 4U);
    EXPECT_EQ(stemLength(L".env", false), 4U);
}

TEST(FilesNames, WritesSizes)
{
    EXPECT_EQ(sizeText(0, ','), "0 B");
    EXPECT_EQ(sizeText(1'000, ','), "1,0 KB");
    EXPECT_EQ(sizeText(3'565'158, '.'), "3.4 MB");
    EXPECT_EQ(sizeText(52ULL << 30, ','), "52 GB");
}

TEST(FilesDrop, DoesWhatWindowsDoes)
{
    const std::vector<std::wstring> one{L"C:\\a\\x.txt"};
    EXPECT_EQ(dropOn(one, L"C:\\b", {}, {}), Drop::Move);
    EXPECT_EQ(dropOn(one, L"D:\\b", {}, {}), Drop::Copy);
    EXPECT_EQ(dropOn(one, L"C:\\b", {.control = true}, {}), Drop::Copy);
    EXPECT_EQ(dropOn(one, L"D:\\b", {.shift = true}, {}), Drop::Move);
    EXPECT_EQ(dropOn(one, L"D:\\b", {.control = true, .shift = true}, {}), Drop::Link);
    EXPECT_EQ(dropOn(one, L"C:\\a", {}, {}), Drop::None); // it is there
    EXPECT_EQ(dropOn(one, L"C:\\a", {.control = true}, {}), Drop::Copy);
    EXPECT_EQ(dropOn({L"C:\\a"}, L"C:\\a\\b", {}, {}), Drop::None); // into itself
    EXPECT_EQ(dropOn(one, L"C:\\b", {}, {.copy = true, .move = false}), Drop::Copy);
    EXPECT_EQ(dropOn(one, L"C:\\b", {.shift = true}, {.copy = true, .move = false}), Drop::None);
    EXPECT_EQ(dropOn({}, L"C:\\b", {}, {}), Drop::None);
}

} // namespace
