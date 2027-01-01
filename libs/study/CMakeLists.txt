# rmw::study — the study timer without Windows: focus and rest, the subjects, what was studied, what Toggl
# Track is asked and answers, and what Discord shows meanwhile. rmw-core does the rest (apps/core/src/Study.cpp).

rmw_add_library(study
    SOURCES
        src/Discord.cpp
        src/Journal.cpp
        src/Timer.cpp
        src/Toggl.cpp
    PUBLIC_DEPS
        rmw::base
        rmw::domain
        rmw::json
)
