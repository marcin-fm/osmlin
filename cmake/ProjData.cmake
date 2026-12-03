# Use the CRS database that matches the PROJ sources compiled into OsmAndCore.
find_program(EXE_SQLITE3 NAMES sqlite3 REQUIRED)
set(proj_source "${OSMAND_ROOT}/core/externals/proj/upstream.patched")
file(STRINGS "${proj_source}/src/proj.h" proj_version_defines
    REGEX "^#define PROJ_VERSION_(MAJOR|MINOR|PATCH) [0-9]+")
string(JOIN "." proj_version ${proj_version_defines})
string(REGEX REPLACE "#define PROJ_VERSION_[A-Z]+ " "" proj_version "${proj_version}")

set(proj_data_source "${proj_source}/data")
set(proj_generator "${proj_data_source}/generate_proj_db.cmake")
file(GLOB proj_sql CONFIGURE_DEPENDS "${proj_data_source}/sql/*.sql")
set(osmlin_proj_dir "${CMAKE_BINARY_DIR}/resources/proj")
set(osmlin_proj_db "${osmlin_proj_dir}/proj.db")
add_custom_command(
    OUTPUT "${osmlin_proj_db}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${osmlin_proj_dir}"
    COMMAND "${CMAKE_COMMAND}" -E rm -f "${osmlin_proj_db}"
    COMMAND "${CMAKE_COMMAND}"
        "-DALL_SQL_IN=${osmlin_proj_dir}/all.sql"
        "-DEXE_SQLITE3=${EXE_SQLITE3}"
        "-DPROJ_DB=${osmlin_proj_db}"
        "-DPROJ_VERSION=${proj_version}"
        -P "${proj_generator}"
    COMMAND "${CMAKE_COMMAND}" -E rm -f "${osmlin_proj_dir}/all.sql"
    DEPENDS "${proj_generator}" "${proj_data_source}/sql_filelist.cmake" ${proj_sql}
    WORKING_DIRECTORY "${proj_data_source}"
    VERBATIM
)
add_custom_target(osmlin-proj-data DEPENDS "${osmlin_proj_db}")
