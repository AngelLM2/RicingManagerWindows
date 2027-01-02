# Puts the bar's look inside rmw-bar.exe: its .slint files, their icons and the font. One file to update and
# nothing to miss at run time; Slint compiles the text when a bar is made (docs/history/adr/0028).
#
#   rmw_embed_bar_ui(<target> <folder of the .slint files> <font>)
#
# Run as a script (-P), it writes the C++ file the target compiles.

if(NOT CMAKE_SCRIPT_MODE_FILE)
    include_guard(GLOBAL)
    set(RMW_EMBED_SCRIPT "${CMAKE_CURRENT_LIST_FILE}")

    function(rmw_embed_bar_ui target folder font)
        set(out "${CMAKE_CURRENT_BINARY_DIR}/EmbeddedUi.cpp")
        file(GLOB icons CONFIGURE_DEPENDS "${folder}/icons/*.svg")
        file(GLOB sources CONFIGURE_DEPENDS "${folder}/*.slint")
        add_custom_command(OUTPUT "${out}"
            COMMAND ${CMAKE_COMMAND} "-DFOLDER=${folder}" "-DFONT=${font}" "-DOUT=${out}" -P "${RMW_EMBED_SCRIPT}"
            DEPENDS ${sources} "${font}" ${icons} "${RMW_EMBED_SCRIPT}"
            COMMENT "Embedding the bar's look"
            VERBATIM)
        target_sources(${target} PRIVATE "${out}")
    endfunction()
    return()
endif()

cmake_minimum_required(VERSION 3.28)

# MSVC takes at most 16 KB in one literal and 64 KB in one string: pieces, joined at run time.
set(PIECE 12000)

function(embed_text name file result)
    file(READ "${file}" text)
    # Each icon becomes the picture itself: "icons/wifi.svg" -> "data:image/svg+xml,%3Csvg ...".
    file(GLOB icons RELATIVE "${FOLDER}" "${FOLDER}/icons/*.svg")
    foreach(icon IN LISTS icons)
        file(READ "${FOLDER}/${icon}" picture)
        string(STRIP "${picture}" picture)
        string(REPLACE "%" "%25" picture "${picture}")
        string(REPLACE "#" "%23" picture "${picture}")
        string(REPLACE "<" "%3C" picture "${picture}")
        string(REPLACE ">" "%3E" picture "${picture}")
        string(REPLACE "\"" "%22" picture "${picture}")
        string(REPLACE "@image-url(\"${icon}\")" "@image-url(\"data:image/svg+xml,${picture}\")" text "${text}")
    endforeach()
    if(text MATCHES "@image-url\\(\"(icons/[^\"]*)\"")
        message(FATAL_ERROR "${file}: no such icon: ${CMAKE_MATCH_1}")
    endif()
    string(LENGTH "${text}" length)
    set(out "constexpr std::string_view k${name}[] = {\n")
    set(at 0)
    while(at LESS length)
        string(SUBSTRING "${text}" ${at} ${PIECE} piece)
        string(APPEND out "R\"rmw~(${piece})rmw~\",\n")
        math(EXPR at "${at} + ${PIECE}")
    endwhile()
    string(APPEND out "};\n")
    set(${result} "${out}" PARENT_SCOPE)
endfunction()

# Every source, by its file's name.
file(GLOB sources RELATIVE "${FOLDER}" "${FOLDER}/*.slint")
list(SORT sources)
set(texts "")
set(table "")
foreach(source IN LISTS sources)
    get_filename_component(stem "${source}" NAME_WE)
    string(MAKE_C_IDENTIFIER "${stem}" id)
    embed_text(_${id} "${FOLDER}/${source}" text)
    string(APPEND texts "${text}\n")
    string(APPEND table "    {\"${stem}\", k_${id}},\n")
endforeach()
file(READ "${FONT}" font HEX)
string(REGEX REPLACE "(..)" "0x\\1," font "${font}")
string(REGEX REPLACE "(................................................................................)" "\\1\n" font "${font}")

file(WRITE "${OUT}.new" "// Written by cmake/RmwEmbed.cmake from apps/bar/ui: do not edit.
#include \"EmbeddedUi.hpp\"
#include \"WidgetKinds.hpp\"

#include <functional>
#include <map>
#include <span>
#include <string>

namespace rmw::barapp
{
namespace
{

${texts}struct Source
{
    std::string_view name;
    std::span<const std::string_view> pieces;
};
constexpr Source kSources[] = {
${table}};

constexpr unsigned char kFont[] = {
${font}};

std::string textOf(std::string_view name)
{
    std::string text;
    for (const Source& source : kSources)
    {
        if (source.name == name)
        {
            for (const std::string_view piece : source.pieces)
            {
                text += piece;
            }
        }
    }
    return text;
}

} // namespace

std::string_view builtinSources() noexcept
{
    static const std::string text = textOf(\"base\") + textOf(\"widgets\");
    return text;
}

std::string_view uiSource(std::string_view name)
{
    static std::map<std::string, std::string, std::less<>> made;
    const auto known = made.find(name);
    if (known != made.end())
    {
        return known->second;
    }
    const std::string own = textOf(name);
    const bool alone = own.empty() || name == \"base\";
    // The island is drawn with the pieces of the desktop's widgets.
    const std::string between = name == \"island\" ? textOf(\"desk\") : std::string();
    return made.emplace(std::string(name), alone ? own : textOf(\"base\") + between + own).first->second;
}

std::string_view trayPanelSource()
{
    static const std::string text = std::string(builtinSources()) + textOf(\"tray-panel\");
    return text;
}

std::string_view startMenuSource()
{
    return uiSource(\"start\");
}

std::span<const unsigned char> barFont() noexcept
{
    return kFont;
}

} // namespace rmw::barapp
")
file(COPY_FILE "${OUT}.new" "${OUT}" ONLY_IF_DIFFERENT)
file(REMOVE "${OUT}.new")
file(TOUCH_NOCREATE "${OUT}")
