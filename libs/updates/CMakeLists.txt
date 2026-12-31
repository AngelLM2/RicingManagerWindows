# rmw::updates — a new version of the app (ADR-0031) without Windows: what the release says, where it may
# come from, when it may be installed and what is remembered between runs. rmw-core does the rest.

rmw_add_library(updates
    SOURCES
        src/Updates.cpp
    PUBLIC_DEPS
        rmw::base
        rmw::domain
    PRIVATE_DEPS
        rmw::json
)
