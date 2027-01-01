#include "Shape.hpp"

#include <algorithm>
#include <array>
#include <string>
#include <vector>

// What is said of a model, and what its clips' names say.
namespace rmw::model
{
namespace
{

struct Said
{
    std::string_view english;
    std::string_view portuguese;
};

constexpr std::array<Said, 12> kProblems = {{
    {"", ""},
    {"This is not a 3D model we can read. It has to be one .glb file.",
     "Este não é um modelo 3D que sabemos ler. Precisa ser um arquivo .glb."},
    {"This model is in an old format. Export it again as glTF 2.0 (.glb).",
     "Este modelo está num formato antigo. Exporte de novo como glTF 2.0 (.glb)."},
    {"This file is too big for a companion.", "Este arquivo é grande demais para um bichinho."},
    {"This model has too much detail for a companion. Try a simpler one.",
     "Este modelo tem detalhes demais para um bichinho. Tente um mais simples."},
    {"This file is damaged or incomplete.", "Este arquivo está danificado ou incompleto."},
    {"Parts of this model are in other files. Export it again as a single .glb.",
     "Partes deste modelo estão em outros arquivos. Exporte de novo como um único .glb."},
    {"This model was saved compressed. Export it again without compression.",
     "Este modelo foi salvo comprimido. Exporte de novo sem compressão."},
    {"This model's pictures are in a format we do not read. Export it again with PNG or JPEG.",
     "As imagens deste modelo estão num formato que não lemos. Exporte de novo com PNG ou JPEG."},
    {"This model was saved in a way we do not read. Open it in a 3D program and export it again as .glb.",
     "Este modelo foi salvo de um jeito que não lemos. Abra num programa 3D e exporte de novo como .glb."},
    {"This model needs something we do not have. Export it again as a plain .glb.",
     "Este modelo precisa de algo que não temos. Exporte de novo como um .glb simples."},
    {"There is nothing to see in this model.", "Não há nada para ver neste modelo."},
}};

constexpr std::array<Said, 6> kNotes = {{
    {"Very detailed: drawn a little simpler, to stay light.",
     "Muito detalhado: desenhado um pouco mais simples, para ficar leve."},
    {"One of its pictures could not be opened.", "Uma das imagens dele não pôde ser aberta."},
    {"Its face does not move by itself.", "O rosto dele não se mexe sozinho."},
    {"Its points and lines are not drawn.", "Os pontos e as linhas dele não são desenhados."},
    {"It has no movements of its own: it gets ours.", "Não tem movimentos próprios: ganha os nossos."},
    {"It has movements, but we do not know which is which: it gets ours.",
     "Tem movimentos, mas não sabemos qual é qual: ganha os nossos."},
}};

constexpr std::array<std::string_view, kActions> kIds = {"idle", "walk", "run", "jump", "sit", "sleep"};

// (Without accents, in lower case.)
struct Word
{
    std::string_view word;
    Action action;
};
constexpr std::array kWords = std::to_array<Word>({
    {"idle", Action::Idle},       {"idling", Action::Idle},      {"stand", Action::Idle},
    {"standing", Action::Idle},   {"breathe", Action::Idle},     {"breathing", Action::Idle},
    {"parado", Action::Idle},     {"parada", Action::Idle},      {"ocioso", Action::Idle},
    {"ociosa", Action::Idle},     {"espera", Action::Idle},      {"esperando", Action::Idle},
    {"repouso", Action::Idle},    {"respirando", Action::Idle},  {"respirar", Action::Idle},
    {"walk", Action::Walk},       {"walking", Action::Walk},     {"walks", Action::Walk},
    {"walkcycle", Action::Walk},  {"walkloop", Action::Walk},    {"andar", Action::Walk},
    {"andando", Action::Walk},    {"anda", Action::Walk},        {"caminhar", Action::Walk},
    {"caminhando", Action::Walk}, {"caminhada", Action::Walk},   {"caminha", Action::Walk},
    {"run", Action::Run},         {"running", Action::Run},      {"runs", Action::Run},
    {"runcycle", Action::Run},    {"runloop", Action::Run},      {"sprint", Action::Run},
    {"gallop", Action::Run},      {"jog", Action::Run},          {"jogging", Action::Run},
    {"correr", Action::Run},      {"correndo", Action::Run},     {"corrida", Action::Run},
    {"corre", Action::Run},       {"galope", Action::Run},       {"galopando", Action::Run},
    {"jump", Action::Jump},       {"jumping", Action::Jump},     {"jumps", Action::Jump},
    {"hop", Action::Jump},        {"leap", Action::Jump},        {"pular", Action::Jump},
    {"pulando", Action::Jump},    {"pulo", Action::Jump},        {"pula", Action::Jump},
    {"saltar", Action::Jump},     {"saltando", Action::Jump},    {"salto", Action::Jump},
    {"sit", Action::Sit},         {"sitting", Action::Sit},      {"seated", Action::Sit},
    {"sits", Action::Sit},        {"sentar", Action::Sit},       {"sentado", Action::Sit},
    {"sentada", Action::Sit},     {"sentando", Action::Sit},     {"senta", Action::Sit},
    {"sleep", Action::Sleep},     {"sleeping", Action::Sleep},   {"sleeps", Action::Sleep},
    {"asleep", Action::Sleep},    {"nap", Action::Sleep},        {"dormir", Action::Sleep},
    {"dormindo", Action::Sleep},  {"dorme", Action::Sleep},      {"sono", Action::Sleep},
    {"cochilo", Action::Sleep},   {"cochilando", Action::Sleep},
});
// What programs put around the name, which says nothing.
constexpr std::array kNothing = std::to_array<std::string_view>(
    {"armature",  "action", "anim",   "animation", "animations", "animacao",  "base",      "layer",
     "baselayer", "loop",   "cycle",  "ciclo",     "rig",        "skeleton",  "esqueleto", "mixamo",
     "com",       "take",   "in",     "place",     "inplace",    "character", "root",      "the",
     "a",         "o",      "normal", "default",   "basic",      "armacao",   "acao"});
// What makes it some other thing: half a jump, a walk backwards.
constexpr std::array kOther = std::to_array<std::string_view>(
    {"back",    "backward", "backwards", "left",   "right",  "start",     "end",     "stop",  "land",
     "landing", "to",       "attack",    "shoot",  "gun",    "sword",     "hit",     "death", "die",
     "turn",    "up",       "down",      "strafe", "crouch", "carry",     "hold",    "tras",  "esquerda",
     "direita", "inicio",   "fim",       "ataque", "morte",  "machucado", "injured", "fall",  "falling"});

// Words in lower case, without accents: split where letters end, and where a small one meets a large one.
std::vector<std::string> wordsIn(std::string_view text)
{
    std::vector<std::string> words;
    std::string word;
    bool wasSmall = false;
    const auto ends = [&] {
        if (!word.empty())
        {
            words.push_back(std::move(word));
            word.clear();
        }
        wasSmall = false;
    };
    for (std::size_t i = 0; i < text.size() && words.size() < 32; ++i)
    {
        const char c = text[i];
        if (c >= 'a' && c <= 'z')
        {
            word.push_back(c);
            wasSmall = true;
        }
        else if (c >= 'A' && c <= 'Z')
        {
            if (wasSmall)
            {
                ends();
            }
            word.push_back(static_cast<char>(c - 'A' + 'a'));
        }
        else if ((c == '\xCC' || c == '\xCD') && i + 1 < text.size())
        {
            ++i; // an accent by itself, after its letter
        }
        else if (c == '\xC3' && i + 1 < text.size())
        {
            // The accented letters of Portuguese: U+00C0 to U+00FF.
            const auto second = static_cast<unsigned char>(text[++i]);
            constexpr std::string_view kPlain =
                "aaaaaaaceeeeiiiidnooooo ouuuuypsaaaaaaaceeeeiiiidnooooo ouuuuypy";
            if (second >= 0x80 && second < 0xC0)
            {
                word.push_back(kPlain[second - 0x80U]);
            }
        }
        else
        {
            ends();
        }
    }
    ends();
    return words;
}

} // namespace

bool namesHead(std::string_view node)
{
    constexpr std::array kAround = std::to_array<std::string_view>(
        {"mixamorig", "bone", "joint", "def", "bip", "j", "b", "c", "m", "jnt", "osso"});
    bool head = false;
    for (const std::string& word : wordsIn(node))
    {
        if (word == "head" || word == "cabeca")
        {
            head = true;
        }
        else if (std::ranges::find(kAround, word) == kAround.end())
        {
            return false;
        }
    }
    return head;
}

std::string_view idOf(Action action) noexcept
{
    const auto i = static_cast<std::size_t>(action);
    return i < kIds.size() ? kIds[i] : std::string_view();
}

Problem problemOf(const Error& error) noexcept
{
    const auto code = error.nativeCode();
    return code > 0 && code < static_cast<std::int64_t>(kProblems.size()) ? static_cast<Problem>(code)
                                                                          : Problem::None;
}

std::string_view wordsOf(Problem problem, bool portuguese) noexcept
{
    const auto i = static_cast<std::size_t>(problem);
    return i >= kProblems.size() ? std::string_view()
           : portuguese          ? kProblems[i].portuguese
                                 : kProblems[i].english;
}

std::string_view wordsOf(Note note, bool portuguese) noexcept
{
    const auto i = static_cast<std::size_t>(note);
    return i >= kNotes.size() ? std::string_view() : portuguese ? kNotes[i].portuguese : kNotes[i].english;
}

std::optional<Named> actionNamed(std::string_view clip)
{
    std::optional<Named> found;
    int sure = 0;
    for (const std::string& word : wordsIn(clip))
    {
        if (const auto known = std::ranges::find(kWords, word, &Word::word); known != kWords.end())
        {
            // Two of them: "Jump_Idle" is a jump, "Sitting_Idle" a seat; what is rarest says more.
            if (found)
            {
                sure += found->action == known->action ? 0 : 2;
            }
            if (!found || known->action > found->action)
            {
                found = Named{known->action, 0};
            }
        }
        else if (std::ranges::find(kOther, word) != kOther.end())
        {
            sure += 4;
        }
        else if (std::ranges::find(kNothing, word) == kNothing.end())
        {
            ++sure;
        }
    }
    if (found)
    {
        found->sure = sure;
    }
    return found;
}

} // namespace rmw::model
