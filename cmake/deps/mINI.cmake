include_guard(GLOBAL)
include(FetchContent)

FetchContent_Declare(mINI
    GIT_REPOSITORY https://github.com/metayeti/mINI.git
    GIT_TAG        0.9.20
    GIT_SHALLOW    TRUE
    GIT_PROGRESS   TRUE
    SYSTEM
    EXCLUDE_FROM_ALL
)
FetchContent_MakeAvailable(mINI)
