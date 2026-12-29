# Unity Test Build Configuration for Hydrogen
#
# This file contains the Unity test build configuration.
#
# Usage:
# cmake --build . --target unity_tests       : Build Unity unit tests with coverage
# cmake --build . --target all_variants      : Build all variants including Unity tests
#
# Unity Tests Integration
#
# This section integrates Unity unit tests directly into the main build system
# instead of using a separate CMakeLists.txt file. This allows for parallel builds
# and better integration while maintaining the separate build/unity/src structure.

# Unity framework path
set(UNITY_FRAMEWORK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/framework/Unity")

# Unity test source files - search recursively to support directory structure
file(GLOB_RECURSE UNITY_TEST_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/src/*_test*.c")

# Unity framework source
set(UNITY_FRAMEWORK_SOURCES
    ${UNITY_FRAMEWORK_DIR}/src/unity.c
)

# Add mock sources for Unity tests
set(UNITY_MOCK_SOURCES
    ${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_libwebsockets.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_libmicrohttpd.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_launch.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_status.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_landing.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_network.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_system.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_crypto.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_threads.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_pthread.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_libpq.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_libmysqlclient.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_libmariadb.c
     ${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_libdb2.c
     ${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_libodbc.c
     ${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_libfbclient.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_libsqlite3.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_terminal_websocket.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_database_migrations.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_db2_transaction.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_database_engine.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_dbqueue.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_generate_query_id.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_prepare_and_submit_query.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_webserver_core.c
     ${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_api_utils.c
     ${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_auth_service.c
     ${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_auth_service_login.c
     ${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_auth_service_jwt.c
     ${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_conduit_helpers.c
     ${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_auth_chat_deps.c
     ${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_chat_proxy.c
     ${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_chat_engine_cache.c
     ${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_scoreboard_json.c
)

# Print-specific mock sources (only linked to print tests)
set(UNITY_PRINT_MOCK_SOURCES
    ${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_logging.c
)

# Create Unity test object files in build/unity/src directory structure (same as original)
# Include hydrogen.c for coverage instrumentation consistency, but don't link it into test executables
set(UNITY_HYDROGEN_SOURCES ${HYDROGEN_SOURCES})
# Add query execution helpers
list(APPEND UNITY_HYDROGEN_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/../src/api/conduit/helpers/query_exec_helpers.c")
set(UNITY_HYDROGEN_SOURCES_FOR_LINKING ${UNITY_HYDROGEN_SOURCES})
list(REMOVE_ITEM UNITY_HYDROGEN_SOURCES_FOR_LINKING "${CMAKE_CURRENT_SOURCE_DIR}/../src/hydrogen.c")

set(UNITY_OBJECT_FILES "")

# Create object files for Unity sources (shared across all tests)
foreach(SOURCE_FILE ${UNITY_HYDROGEN_SOURCES})
    # Get relative path from src directory
    file(RELATIVE_PATH REL_PATH "${CMAKE_CURRENT_SOURCE_DIR}/../src" ${SOURCE_FILE})
    get_filename_component(OBJ_DIR ${REL_PATH} DIRECTORY)
    get_filename_component(OBJ_BASENAME ${REL_PATH} NAME_WE)

    # Set up output directory structure to mirror source in build/unity/src/
    if(OBJ_DIR)
        set(OUTPUT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../build/unity/src/${OBJ_DIR}")
        set(OUTPUT_OBJ "${OUTPUT_DIR}/${OBJ_BASENAME}.o")
    else()
        set(OUTPUT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../build/unity/src")
        set(OUTPUT_OBJ "${OUTPUT_DIR}/${OBJ_BASENAME}.o")
    endif()

    # Check if this is a websocket, terminal, mdns, postgresql, mysql, db2, sqlite, migration, bootstrap, conduit, launch, queue, or auth source file to include mock headers
    string(FIND "${SOURCE_FILE}" "websocket" IS_WEBSOCKET_SOURCE)
    string(FIND "${SOURCE_FILE}" "terminal" IS_TERMINAL_SOURCE)
    string(FIND "${SOURCE_FILE}" "mdns" IS_MDNS_SOURCE)
    string(FIND "${SOURCE_FILE}" "postgresql" IS_POSTGRESQL_SOURCE)
    string(FIND "${SOURCE_FILE}" "mariadb" IS_MARIADB_SOURCE)
    string(FIND "${SOURCE_FILE}" "mysql" IS_MYSQL_SOURCE)
    string(FIND "${SOURCE_FILE}" "db2" IS_DB2_SOURCE)
    string(FIND "${SOURCE_FILE}" "mssql" IS_MSSQL_SOURCE)
    string(FIND "${SOURCE_FILE}" "firebird" IS_FIREBIRD_SOURCE)
    string(FIND "${SOURCE_FILE}" "sqlite" IS_SQLITE_SOURCE)
    string(FIND "${SOURCE_FILE}" "migration" IS_MIGRATION_SOURCE)
    string(FIND "${SOURCE_FILE}" "bootstrap" IS_BOOTSTRAP_SOURCE)
    string(FIND "${SOURCE_FILE}" "conduit" IS_CONDUIT_SOURCE)
    string(FIND "${SOURCE_FILE}" "launch" IS_LAUNCH_SOURCE)
    string(FIND "${SOURCE_FILE}" "queue" IS_QUEUE_SOURCE)
    string(FIND "${SOURCE_FILE}" "/oidc/oidc_" IS_OIDC_SOURCE)
    string(FIND "${SOURCE_FILE}" "auth" IS_AUTH_SOURCE)
    string(FIND "${SOURCE_FILE}" "wschat" IS_WSCHAT_SOURCE)
    string(FIND "${SOURCE_FILE}" "/dbqueue/" IS_DBQUEUE_SOURCE)
    string(FIND "${SOURCE_FILE}" "database" IS_DATABASE_SOURCE)
    string(FIND "${SOURCE_FILE}" "readiness/readiness.c" IS_READINESS_SOURCE)
    string(FIND "${SOURCE_FILE}" "scripting_api_llm.c" IS_SCRIPTING_LLM_SOURCE)
    string(FIND "${SOURCE_FILE}" "scripting_api_query_wait.c" IS_SCRIPTING_QUERY_WAIT_SOURCE)
    string(FIND "${SOURCE_FILE}" "scripting_api_query_submit.c" IS_SCRIPTING_QUERY_SUBMIT_SOURCE)
    string(FIND "${SOURCE_FILE}" "scripting_api_query_resolve.c" IS_SCRIPTING_QUERY_RESOLVE_SOURCE)
    string(FIND "${SOURCE_FILE}" "system/jobs/jobs.c" IS_SYSTEM_JOBS_SOURCE)
    string(FIND "${SOURCE_FILE}" "mutex/mutex.c" IS_MUTEX_SOURCE)
    string(FIND "${SOURCE_FILE}" "database/database_cache.c" IS_DATABASE_CACHE_SOURCE)
    string(FIND "${SOURCE_FILE}" "api/nats/status/status.c" IS_NATS_STATUS_API_SOURCE)
    string(FIND "${SOURCE_FILE}" "api/nats/instances/instances.c" IS_NATS_INSTANCES_API_SOURCE)
    string(FIND "${SOURCE_FILE}" "api/cors/fetch/fetch.c" IS_CORS_FETCH_API_SOURCE)
    string(FIND "${SOURCE_FILE}" "scripting_session.c" IS_SCRIPTING_SESSION_SOURCE)
    if(IS_SCRIPTING_SESSION_SOURCE GREATER -1)
        # Real allocator. Unity malloc-failure injection must not drop a bound session.
        set(MOCK_DEFINES "")
        set(MOCK_INCLUDES "")
    elseif(IS_WEBSOCKET_SOURCE GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_LIBWEBSOCKETS")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_SYSTEM")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_PTHREAD")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_pthread.h")
        set(MOCK_DEFINES ${MOCK_DEFINES_LIST})
        unset(MOCK_DEFINES_LIST)
    elseif(IS_TERMINAL_SOURCE GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_LIBMICROHTTPD")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_SYSTEM")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_PTHREAD")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_system.h")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_pthread.h")
        set(MOCK_DEFINES ${MOCK_DEFINES_LIST})
        unset(MOCK_DEFINES_LIST)
    elseif(IS_MDNS_SOURCE GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_SYSTEM")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_THREADS")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_system.h")
        # Add USE_MOCK_NETWORK for mdns source files that CALL (but do not
        # DEFINE) network functions like get_network_info and create_multicast_socket.
        # This allows error-path tests to mock those calls within the source code
        # itself (not just in the test file). mdns_server_socket.c DEFINES
        # create_multicast_socket and must be excluded — including mock_network.h
        # there would rename its own definition to mock_create_multicast_socket,
        # colliding with the mock implementation in mock_network.c.
        string(FIND "${SOURCE_FILE}" "mdns_server_socket.c" IS_MDNS_SOCKET_SOURCE)
        if(IS_MDNS_SOCKET_SOURCE EQUAL -1)
            list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_NETWORK")
            list(APPEND MOCK_DEFINES_LIST "-include")
            list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_network.h")
        endif()
        set(MOCK_DEFINES ${MOCK_DEFINES_LIST})
        unset(MOCK_DEFINES_LIST)
        unset(IS_MDNS_SOCKET_SOURCE)
    elseif(IS_POSTGRESQL_SOURCE GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_LIBPQ")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_SYSTEM")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_system.h")
        set(MOCK_DEFINES ${MOCK_DEFINES_LIST})
        unset(MOCK_DEFINES_LIST)
    elseif(IS_MYSQL_SOURCE GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_LIBMYSQLCLIENT")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_SYSTEM")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_system.h")
        set(MOCK_DEFINES ${MOCK_DEFINES_LIST})
        unset(MOCK_DEFINES_LIST)
    elseif(IS_MARIADB_SOURCE GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_LIBMARIADB")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_SYSTEM")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_system.h")
        set(MOCK_DEFINES ${MOCK_DEFINES_LIST})
        unset(MOCK_DEFINES_LIST)
    elseif(IS_DB2_SOURCE GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_LIBDB2")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_SYSTEM")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_system.h")
        set(MOCK_DEFINES ${MOCK_DEFINES_LIST})
        unset(MOCK_DEFINES_LIST)
    elseif(IS_MSSQL_SOURCE GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_LIBODBC")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_SYSTEM")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_system.h")
        set(MOCK_DEFINES ${MOCK_DEFINES_LIST})
        unset(MOCK_DEFINES_LIST)
    elseif(IS_FIREBIRD_SOURCE GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_LIBFBC")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_SYSTEM")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_system.h")
        set(MOCK_DEFINES ${MOCK_DEFINES_LIST})
        unset(MOCK_DEFINES_LIST)
    elseif(IS_SQLITE_SOURCE GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_LIBSQLITE3")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_SYSTEM")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_system.h")
        set(MOCK_DEFINES ${MOCK_DEFINES_LIST})
        unset(MOCK_DEFINES_LIST)
    elseif(IS_MIGRATION_SOURCE GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_DATABASE_ENGINE")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_DB2_TRANSACTION")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_SYSTEM")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_system.h")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_database_engine.h")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_db2_transaction.h")
        set(MOCK_DEFINES ${MOCK_DEFINES_LIST})
        unset(MOCK_DEFINES_LIST)
    elseif(IS_BOOTSTRAP_SOURCE GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_DATABASE_ENGINE")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_SYSTEM")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_system.h")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_database_engine.h")
        set(MOCK_DEFINES ${MOCK_DEFINES_LIST})
        unset(MOCK_DEFINES_LIST)
    elseif(IS_CONDUIT_SOURCE GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        # Don't use mock for generate_query_id when compiling its own test file
        # Don't use prepare_and_submit_query mock when compiling its own test file
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_SYSTEM")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_system.h")
        if(${SOURCE_FILE} MATCHES "query_execution.c")
            if(${TEST_SOURCE} MATCHES "query_execution_test_prepare_and_submit_query.c")
                list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_DBQUEUE")
            elseif(${TEST_SOURCE} MATCHES "query_execution_test_generate_query_id.c")
                list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_PREPARE_AND_SUBMIT_QUERY")
                list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_DBQUEUE")
            else()
                list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_PREPARE_AND_SUBMIT_QUERY")
                list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_DBQUEUE")
                list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_GENERATE_QUERY_ID")
            endif()
        else()
            list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_GENERATE_QUERY_ID")
            list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_PREPARE_AND_SUBMIT_QUERY")
            list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_DBQUEUE")
        endif()
        # Only redirect the database-dependent conduit helpers to fakes when
        # compiling the cap_query request handler for its dedicated unit test.
        # Other conduit tests rely on the real helper implementations.
        if(${TEST_SOURCE} MATCHES "cap_query_test_handle_conduit_cap_query_request.c")
            list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_CONDUIT_HELPERS")
        endif()
        # claim_params.c sends JSON through api_send_json_response. The Unity
        # object is shared, so the mock applies to every test. Unconfigured
        # connections never call it.
        if(${SOURCE_FILE} MATCHES "helpers/claim_params.c")
            list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_API_UTILS")
            list(APPEND MOCK_DEFINES_LIST "-include")
            list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_api_utils.h")
        endif()
        set(MOCK_DEFINES ${MOCK_DEFINES_LIST})
        unset(MOCK_DEFINES_LIST)
    elseif(IS_LAUNCH_SOURCE GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        set(MOCK_DEFINES "-DUSE_MOCK_LAUNCH")
    elseif(IS_MUTEX_SOURCE GREATER -1)
        # mutex.c contains mutex_lock_with_timeout which calls pthread_mutex_timedlock.
        # When USE_MOCK_PTHREAD is defined, that call redirects to mock_pthread_mutex_timedlock
        # (defined in mock_pthread.c). The mock delegates to the real function when no
        # failure is requested, so existing mutex tests that rely on real pthread behavior
        # continue to work. Tests needing to force a timed-lock failure (e.g.
        # heartbeat_test_missing_coverage) use mock_pthread_set_mutex_timedlock_failure(1).
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_PTHREAD")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_pthread.h")
        set(MOCK_DEFINES ${MOCK_DEFINES_LIST})
        unset(MOCK_DEFINES_LIST)
    elseif(IS_DBQUEUE_SOURCE GREATER -1)
        # dbqueue source files need database engine mocks so database_engine_*
        # calls redirect to mocks during testing. We do NOT enable USE_MOCK_DBQUEUE
        # here because that would redefine dbqueue function names in those source
        # files, conflicting with the mock implementations in mock_dbqueue.c.
        # The dbqueue functions themselves are provided by mock_dbqueue.c at link
        # time via the test binary.
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_DATABASE_ENGINE")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_SYSTEM")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_PTHREAD")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_system.h")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_database_engine.h")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_pthread.h")
        set(MOCK_DEFINES ${MOCK_DEFINES_LIST})
        unset(MOCK_DEFINES_LIST)
    elseif(IS_QUEUE_SOURCE GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_SYSTEM")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_system.h")
        set(MOCK_DEFINES ${MOCK_DEFINES_LIST})
        unset(MOCK_DEFINES_LIST)
    elseif(IS_OIDC_SOURCE GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_SYSTEM")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_CRYPTO")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_system.h")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_crypto.h")
        set(MOCK_DEFINES ${MOCK_DEFINES_LIST})
        unset(MOCK_DEFINES_LIST)
    elseif(IS_AUTH_SOURCE GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_CRYPTO")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_SYSTEM")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_LIBMICROHTTPD")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_API_UTILS")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_AUTH_SERVICE_JWT")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_DBQUEUE")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_AUTH_CHAT_DEPS")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_crypto.h")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_system.h")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_libmicrohttpd.h")
        set(MOCK_DEFINES ${MOCK_DEFINES_LIST})
        unset(MOCK_DEFINES_LIST)
    elseif(IS_WSCHAT_SOURCE GREATER -1)
        # Chat proxy / websocket-chat helpers: inject malloc/calloc/strdup
        # fault injection so tests can exercise allocation-failure paths.
        # Also redirect the database engine and database queue manager so the
        # storage helpers (store/retrieve/segment/exist/etc.) can be unit
        # tested without a live database connection.
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_SYSTEM")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_DATABASE_ENGINE")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_DBQUEUE")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_system.h")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_database_engine.h")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_dbqueue.h")
        # The chat health unit tests need the proxy network call replaced with a
        # fake so they can run without a live AI provider. Apply the override
        # ONLY when compiling health.c; proxy.c must NOT be compiled with the
        # override or its real chat_proxy_send_request definition would be
        # renamed into the mock and collide with mock_chat_proxy.c.
        if(${SOURCE_FILE} MATCHES "helpers/health\\.c")
            list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_CHAT_PROXY")
            list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_PTHREAD")
            list(APPEND MOCK_DEFINES_LIST "-include")
            list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_chat_proxy.h")
            list(APPEND MOCK_DEFINES_LIST "-include")
            list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_pthread.h")
        endif()
        # auth_chat tests rely on auth_chat_deps mock to redirect the proxy
        # call (chat_proxy_send_with_retry) inside chat_local_mcp_complete_request
        # in local_mcp.c. Apply ONLY when compiling local_mcp.c — proxy.c must
        # NOT be compiled with this rename or its real definition would collide
        # with the mock in mock_auth_chat_deps.c. Same discipline as the
        # health.c / mock_chat_proxy pair above.
        if(${SOURCE_FILE} MATCHES "helpers/local_mcp\\.c")
            list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_AUTH_CHAT_DEPS")
            list(APPEND MOCK_DEFINES_LIST "-include")
            list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_auth_chat_deps.h")
        endif()
        set(MOCK_DEFINES ${MOCK_DEFINES_LIST})
        unset(MOCK_DEFINES_LIST)
    elseif(IS_DATABASE_CACHE_SOURCE GREATER -1)
        # database_cache.c guards its entries array with pthread_rwlock_* calls.
        # Force-include mock_pthread.h (in addition to the database mock_system.h)
        # so those calls redirect to mock_pthread_rwlock_*, which delegate to the
        # real functions unless a failure is requested. Tests can then drive the
        # lock-acquisition failure paths with mock_pthread_set_rwlock_rdlock_failure()
        # and mock_pthread_set_rwlock_wrlock_failure().
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_SYSTEM")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_PTHREAD")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_system.h")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_pthread.h")
        set(MOCK_DEFINES ${MOCK_DEFINES_LIST})
        unset(MOCK_DEFINES_LIST)
    elseif(IS_DATABASE_SOURCE GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_SYSTEM")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_PTHREAD")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_system.h")
        set(MOCK_DEFINES ${MOCK_DEFINES_LIST})
        unset(MOCK_DEFINES_LIST)
    elseif(IS_READINESS_SOURCE GREATER -1)
        # Redirect database_get_readiness (used by the readiness endpoint) to
        # the mock so tests can inject a DatabaseReadiness snapshot.
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_DATABASE_ENGINE")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_SYSTEM")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_database_engine.h")
        set(MOCK_DEFINES ${MOCK_DEFINES_LIST})
        unset(MOCK_DEFINES_LIST)
    elseif(IS_SCRIPTING_LLM_SOURCE GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_SYSTEM")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_DBQUEUE")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_AUTH_CHAT_DEPS")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_CHAT_ENGINE_CACHE")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_system.h")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_dbqueue.h")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_auth_chat_deps.h")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_chat_engine_cache.h")
        set(MOCK_DEFINES ${MOCK_DEFINES_LIST})
        unset(MOCK_DEFINES_LIST)
    elseif(IS_SCRIPTING_QUERY_WAIT_SOURCE GREATER -1)
        # H.wait / sync wrappers: mock await_result and calloc for allocation paths
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_SYSTEM")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_DBQUEUE")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_system.h")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_dbqueue.h")
        set(MOCK_DEFINES ${MOCK_DEFINES_LIST})
        unset(MOCK_DEFINES_LIST)
    elseif(IS_SCRIPTING_QUERY_SUBMIT_SOURCE GREATER -1)
        # H.query / altquery / authquery: mock DQM submit, id generation, JWT
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_SYSTEM")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_DBQUEUE")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_GENERATE_QUERY_ID")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_AUTH_SERVICE_JWT")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_system.h")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_dbqueue.h")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_generate_query_id.h")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_auth_service_jwt.h")
        set(MOCK_DEFINES ${MOCK_DEFINES_LIST})
        unset(MOCK_DEFINES_LIST)
    elseif(IS_SYSTEM_JOBS_SOURCE GREATER -1)
        # system/jobs endpoints: mock auth validation, scoreboard snapshot, api utils, and MHD
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_AUTH_SERVICE_JWT")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_API_UTILS")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_SCOREBOARD_JSON")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_LIBMICROHTTPD")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_SYSTEM")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_api_utils.h")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_scoreboard_json.h")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_libmicrohttpd.h")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_system.h")
        set(MOCK_DEFINES ${MOCK_DEFINES_LIST})
        unset(MOCK_DEFINES_LIST)
    elseif(IS_SCRIPTING_QUERY_RESOLVE_SOURCE GREATER -1)
        # resolve_db_queue: mock DQM lookup
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_DBQUEUE")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_dbqueue.h")
        set(MOCK_DEFINES ${MOCK_DEFINES_LIST})
        unset(MOCK_DEFINES_LIST)
    elseif(IS_NATS_STATUS_API_SOURCE GREATER -1 OR IS_NATS_INSTANCES_API_SOURCE GREATER -1)
        # JWT GET handlers. The fake token in the Unity test reaches
        # HTTP 200 only when this translation unit calls the mock
        # extractor. Production builds do not set the define.
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_AUTH_SERVICE_JWT")
        set(MOCK_DEFINES ${MOCK_DEFINES_LIST})
        unset(MOCK_DEFINES_LIST)
    elseif(IS_CORS_FETCH_API_SOURCE GREATER -1)
        # Same JWT mock as the NATS GET handlers. cors/fetch is not an
        # open proxy, and the Unity test never dials a public target.
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_AUTH_SERVICE_JWT")
        set(MOCK_DEFINES ${MOCK_DEFINES_LIST})
        unset(MOCK_DEFINES_LIST)
    else()
        set(MOCK_INCLUDES "")
        set(MOCK_DEFINES "")
    endif()

    # Generate project-specific include flags for Unity (same as main build)
    set(PROJECT_INCLUDE_FLAGS
        "-I${CMAKE_CURRENT_SOURCE_DIR}/.."              # Root: enables <src/...>
        "-I${CMAKE_CURRENT_SOURCE_DIR}/../src"          # Explicit src if needed
        "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests"        # Enables <unity/...>
        "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity"  # Enables <unity/...>
        "-I${CMAKE_CURRENT_SOURCE_DIR}"                 # Current dir
    )

    # Create custom command to compile source file to object file with Unity-specific flags
    add_custom_command(
        OUTPUT ${OUTPUT_OBJ}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${OUTPUT_DIR}
        COMMAND ${CMAKE_C_COMPILER}
            ${HYDROGEN_BASE_CFLAGS}
            -O0 -g -fno-omit-frame-pointer
            --coverage -fprofile-arcs -ftest-coverage
            -DVERSION='"${HYDROGEN_VERSION}"'
            -DRELEASE='"${HYDROGEN_RELEASE}"'
            -DBUILD_TYPE='"Unity"'
            -DUNITY_INCLUDE_DOUBLE
            -DUNITY_TEST_MODE
            -DUSE_MOCK_LOGGING
            -Dlog_this=mock_log_this
            ${MOCK_DEFINES}
            -I${UNITY_FRAMEWORK_DIR}/src
            ${MOCK_INCLUDES}
            ${JANSSON_CFLAGS}
            ${MICROHTTPD_CFLAGS}
            ${WEBSOCKETS_CFLAGS}
            ${BROTLI_CFLAGS}
            ${UUID_CFLAGS}
            ${LUA_CFLAGS}
            ${MAGICKWAND_CFLAGS}
            ${ZLIB_CFLAGS}
            ${MYSQL_CFLAGS}
            ${PROJECT_INCLUDE_FLAGS}
            -c ${SOURCE_FILE} -o ${OUTPUT_OBJ}
        DEPENDS ${SOURCE_FILE}
        COMMENT "Compiling ${REL_PATH} to Unity object file"
    )

    list(APPEND UNITY_OBJECT_FILES ${OUTPUT_OBJ})
endforeach()

# Create target that depends on all Unity object files
add_custom_target(unity_objects DEPENDS ${UNITY_OBJECT_FILES})

# Create static library for Unity tests to improve build performance and ccache effectiveness
add_library(hydrogen_unity STATIC ${UNITY_OBJECT_FILES})
add_dependencies(hydrogen_unity unity_objects)

# Set linker language explicitly for the static library
set_target_properties(hydrogen_unity PROPERTIES LINKER_LANGUAGE C)

# Set include directories for the Unity library
target_include_directories(hydrogen_unity PUBLIC ${HYDROGEN_INCLUDE_DIRS})

# Add precompiled headers for hydrogen.h (included in nearly every file)
target_precompile_headers(hydrogen_unity PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../src/hydrogen.h"
)

# Set Unity-specific compile definitions
target_compile_definitions(hydrogen_unity PRIVATE
    VERSION="${HYDROGEN_VERSION}"
    RELEASE="${HYDROGEN_RELEASE}"
    BUILD_TYPE="Unity"
    UNITY_INCLUDE_DOUBLE
    UNITY_TEST_MODE
)

# Create object libraries for Unity components
add_library(unity_framework OBJECT ${UNITY_FRAMEWORK_SOURCES})
target_compile_options(unity_framework PRIVATE
    ${HYDROGEN_BASE_CFLAGS}
    -O0 -g -fno-omit-frame-pointer
    -Wno-double-promotion
    -I${UNITY_FRAMEWORK_DIR}/src
    -DUNITY_INCLUDE_DOUBLE
)

add_library(unity_mocks OBJECT ${UNITY_MOCK_SOURCES})
target_compile_options(unity_mocks PRIVATE
    ${HYDROGEN_BASE_CFLAGS}
    -O0 -g -fno-omit-frame-pointer
    -DVERSION="${HYDROGEN_VERSION}"
    -DRELEASE="${HYDROGEN_RELEASE}"
    -DBUILD_TYPE="Unity"
    -DUNITY_INCLUDE_DOUBLE
    -DUSE_MOCK_LIBWEBSOCKETS
    -DUSE_MOCK_TERMINAL_WEBSOCKET
    -DUSE_MOCK_SYSTEM
    -DUSE_MOCK_CRYPTO
    -I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks
    -I${UNITY_FRAMEWORK_DIR}/src
    ${JANSSON_CFLAGS}
    ${MICROHTTPD_CFLAGS}
    ${WEBSOCKETS_CFLAGS}
    ${BROTLI_CFLAGS}
    ${UUID_CFLAGS}
    ${LUA_CFLAGS}
    ${MAGICKWAND_CFLAGS}
    ${ZLIB_CFLAGS}
    ${MYSQL_CFLAGS}
    ${PROJECT_INCLUDE_FLAGS}
)

add_library(unity_print_mocks OBJECT ${UNITY_PRINT_MOCK_SOURCES})
target_compile_options(unity_print_mocks PRIVATE
    ${HYDROGEN_BASE_CFLAGS}
    -O0 -g -fno-omit-frame-pointer
    -DVERSION="${HYDROGEN_VERSION}"
    -DRELEASE="${HYDROGEN_RELEASE}"
    -DBUILD_TYPE="Unity"
    -DUNITY_INCLUDE_DOUBLE
    -DUSE_MOCK_LOGGING
    -I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks
    -I${UNITY_FRAMEWORK_DIR}/src
    ${JANSSON_CFLAGS}
    ${MICROHTTPD_CFLAGS}
    ${WEBSOCKETS_CFLAGS}
    ${BROTLI_CFLAGS}
    ${UUID_CFLAGS}
    ${LUA_CFLAGS}
    ${MAGICKWAND_CFLAGS}
    ${ZLIB_CFLAGS}
    ${PROJECT_INCLUDE_FLAGS}
)

# Create Unity test executables for each test file
foreach(TEST_SOURCE ${UNITY_TEST_SOURCES})
    get_filename_component(TEST_NAME ${TEST_SOURCE} NAME_WE)

    # Get relative path from tests/unity/src to determine output directory structure
    file(RELATIVE_PATH TEST_REL_PATH "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/src" ${TEST_SOURCE})
    get_filename_component(TEST_DIR ${TEST_REL_PATH} DIRECTORY)

    # Determine output directory - mirror source structure in build/unity/src
    if(TEST_DIR AND NOT TEST_DIR STREQUAL ".")
        set(TEST_OUTPUT_DIR "${CMAKE_BINARY_DIR}/unity/src/${TEST_DIR}")
    else()
        set(TEST_OUTPUT_DIR "${CMAKE_BINARY_DIR}/unity/src")
    endif()

    # Check if this is a websocket, terminal, mdns, postgresql, mysql, db2, sqlite, database, conduit, launch, print, webserver, or auth test to include mock headers
    string(FIND "${TEST_SOURCE}" "websocket" IS_WEBSOCKET_TEST)
    string(FIND "${TEST_SOURCE}" "terminal" IS_TERMINAL_TEST)
    string(FIND "${TEST_SOURCE}" "mdns" IS_MDNS_TEST)
    string(FIND "${TEST_SOURCE}" "postgresql" IS_POSTGRESQL_TEST)
    string(FIND "${TEST_SOURCE}" "mariadb" IS_MARIADB_TEST)
    string(FIND "${TEST_SOURCE}" "mysql" IS_MYSQL_TEST)
    string(FIND "${TEST_SOURCE}" "db2" IS_DB2_TEST)
    string(FIND "${TEST_SOURCE}" "mssql" IS_MSSQL_TEST)
    string(FIND "${TEST_SOURCE}" "sqlite" IS_SQLITE_TEST)
    string(FIND "${TEST_SOURCE}" "database" IS_DATABASE_TEST)
    string(FIND "${TEST_SOURCE}" "conduit" IS_CONDUIT_TEST)
    string(FIND "${TEST_SOURCE}" "launch" IS_LAUNCH_TEST)
    string(FIND "${TEST_SOURCE}" "print" IS_PRINT_TEST)
    string(FIND "${TEST_SOURCE}" "webserver" IS_WEBSERVER_TEST)
    string(FIND "${TEST_SOURCE}" "auth" IS_AUTH_TEST)
    string(FIND "${TEST_SOURCE}" "/oidc/oidc_" IS_OIDC_TEST)
    string(FIND "${TEST_SOURCE}" "scripting_api_llm_test" IS_SCRIPTING_TEST)
    string(FIND "${TEST_SOURCE}" "scripting_api_mail_notify_test_helpers" IS_SCRIPTING_MAIL_NOTIFY_TEST)
        string(FIND "${TEST_SOURCE}" "scripting_api_mail_notify_test" IS_SCRIPTING_MAIL_NOTIFY_TEST)
    string(FIND "${TEST_SOURCE}" "terminal_shell_test_error_paths" IS_TERMINAL_ERROR_PATHS_TEST)
    string(FIND "${TEST_SOURCE}" "terminal_shell_test_mock_failures" IS_TERMINAL_MOCK_FAILURES_TEST)
    string(FIND "${TEST_SOURCE}" "mdns_server_init_test_error_paths" IS_MDNS_ERROR_PATHS_TEST)
    string(FIND "${TEST_SOURCE}" "mdns_server_init_test_setup_hostname" IS_MDNS_SETUP_HOSTNAME_TEST)
    string(FIND "${TEST_SOURCE}" "mdns_server_init_test_allocate" IS_MDNS_ALLOCATE_TEST)
    string(FIND "${TEST_SOURCE}" "system/jobs/jobs_test" IS_SYSTEM_JOBS_TEST)
    if(IS_MDNS_ERROR_PATHS_TEST GREATER -1 OR IS_MDNS_SETUP_HOSTNAME_TEST GREATER -1 OR IS_MDNS_ALLOCATE_TEST GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_NETWORK")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_SYSTEM")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_THREADS")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_LOGGING")
        list(APPEND MOCK_DEFINES_LIST "-Dlog_this=mock_log_this")
        set(MOCK_DEFINES ${MOCK_DEFINES_LIST})
        unset(MOCK_DEFINES_LIST)
    elseif(IS_WEBSOCKET_TEST GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        set(MOCK_DEFINES "-DUSE_MOCK_LIBWEBSOCKETS -DUSE_MOCK_STATUS -DUSE_MOCK_TERMINAL_WEBSOCKET")
    elseif(IS_TERMINAL_ERROR_PATHS_TEST GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_LIBMICROHTTPD")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_SYSTEM")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_LOGGING")
        list(APPEND MOCK_DEFINES_LIST "-Dlog_this=mock_log_this")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_system.h")
        set(MOCK_DEFINES ${MOCK_DEFINES_LIST})
        unset(MOCK_DEFINES_LIST)
    elseif(IS_TERMINAL_MOCK_FAILURES_TEST GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_LIBMICROHTTPD")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_SYSTEM")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_LOGGING")
        list(APPEND MOCK_DEFINES_LIST "-Dlog_this=mock_log_this")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_system.h")
        set(MOCK_DEFINES ${MOCK_DEFINES_LIST})
        unset(MOCK_DEFINES_LIST)
    elseif(IS_TERMINAL_TEST GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        set(MOCK_DEFINES "-DUSE_MOCK_LIBMICROHTTPD")
    elseif(IS_MDNS_TEST GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_SYSTEM")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_THREADS")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_LOGGING")
        list(APPEND MOCK_DEFINES_LIST "-Dlog_this=mock_log_this")
        # Test files that test create_multicast_socket directly must NOT have
        # USE_MOCK_NETWORK defined, because the test calls the real function.
        # Source files (except mdns_server_socket.c) now have USE_MOCK_NETWORK
        # applied via -include mock_network.h, so calls FROM source code to
        # create_multicast_socket are redirected to the mock. But these test
        # files call create_multicast_socket directly to test socket creation
        # behavior, so they need the real function.
        string(FIND "${TEST_SOURCE}" "mdns_server_socket_test_create_multicast_socket.c" IS_MDNS_SOCKET_TEST)
        string(FIND "${TEST_SOURCE}" "mdns_server_test_coverage_helpers.c" IS_MDNS_COVERAGE_TEST)
        if(IS_MDNS_SOCKET_TEST EQUAL -1 AND IS_MDNS_COVERAGE_TEST EQUAL -1)
            list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_NETWORK")
        endif()
        unset(IS_MDNS_SOCKET_TEST)
        unset(IS_MDNS_COVERAGE_TEST)
        set(MOCK_DEFINES ${MOCK_DEFINES_LIST})
        unset(MOCK_DEFINES_LIST)
    elseif(IS_POSTGRESQL_TEST GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        set(MOCK_DEFINES "-DUSE_MOCK_LIBPQ")
    elseif(IS_MYSQL_TEST GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        set(MOCK_DEFINES "-DUSE_MOCK_LIBMYSQLCLIENT")
    elseif(IS_MARIADB_TEST GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        set(MOCK_DEFINES "-DUSE_MOCK_LIBMARIADB")
    elseif(IS_DB2_TEST GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        set(MOCK_DEFINES "-DUSE_MOCK_LIBDB2")
    elseif(IS_MSSQL_TEST GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        set(MOCK_DEFINES "-DUSE_MOCK_LIBODBC")
    elseif(IS_SQLITE_TEST GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        set(MOCK_DEFINES "-DUSE_MOCK_LIBSQLITE3")
    elseif(IS_DATABASE_TEST GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        set(MOCK_DEFINES "-DUSE_MOCK_DATABASE_MIGRATIONS -DUSE_MOCK_DATABASE_ENGINE -DUSE_MOCK_DB2_TRANSACTION -DUSE_MOCK_SYSTEM -DUSE_MOCK_DBQUEUE")
    elseif(IS_CONDUIT_TEST GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        # Don't use mock for generate_query_id in its own test file
        # Don't use mock for prepare_and_submit_query in its own test file
        if(${TEST_SOURCE} MATCHES "query_execution_test_generate_query_id.c")
            set(MOCK_DEFINES "-DUSE_MOCK_GENERATE_QUERY_ID -DUSE_MOCK_PREPARE_AND_SUBMIT_QUERY -DUSE_MOCK_LOGGING -DUSE_MOCK_LIBMICROHTTPD -DUSE_MOCK_SYSTEM -DUSE_MOCK_API_UTILS -Dlog_this=mock_log_this")
        elseif(${TEST_SOURCE} MATCHES "query_execution_test_prepare_and_submit_query.c")
            set(MOCK_DEFINES "-DUSE_MOCK_GENERATE_QUERY_ID -DUSE_MOCK_LOGGING -DUSE_MOCK_LIBMICROHTTPD -DUSE_MOCK_SYSTEM -DUSE_MOCK_API_UTILS -DUSE_MOCK_DBQUEUE -Dlog_this=mock_log_this")
        else()
            set(MOCK_DEFINES "-DUSE_MOCK_GENERATE_QUERY_ID -DUSE_MOCK_PREPARE_AND_SUBMIT_QUERY -DUSE_MOCK_LOGGING -DUSE_MOCK_LIBMICROHTTPD -DUSE_MOCK_SYSTEM -DUSE_MOCK_API_UTILS -Dlog_this=mock_log_this")
        endif()
    elseif(IS_LAUNCH_TEST GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        set(MOCK_DEFINES "-DUSE_MOCK_LAUNCH -DUSE_MOCK_LOGGING -DUSE_MOCK_LIBMICROHTTPD -DUSE_MOCK_SYSTEM -Dlog_this=mock_log_this")
    elseif(IS_PRINT_TEST GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        set(MOCK_DEFINES "-DUSE_MOCK_LOGGING -Dlog_this=mock_log_this")
    elseif(IS_WEBSERVER_TEST GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        set(MOCK_DEFINES "-DUSE_MOCK_WEBSERVER_CORE -DUSE_MOCK_LOGGING -DUSE_MOCK_LIBMICROHTTPD -DUSE_MOCK_SYSTEM -Dlog_this=mock_log_this")
    elseif(IS_OIDC_TEST GREATER -1)
        # OIDC before AUTH: paths like oidc_service_authorize contain "auth"
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_CRYPTO")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_SYSTEM")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_LOGGING")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_LIBMICROHTTPD")
        list(APPEND MOCK_DEFINES_LIST "-Dlog_this=mock_log_this")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_system.h")
        list(APPEND MOCK_DEFINES_LIST "-include")
        list(APPEND MOCK_DEFINES_LIST "${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks/mock_crypto.h")
        set(MOCK_DEFINES ${MOCK_DEFINES_LIST})
        unset(MOCK_DEFINES_LIST)
    elseif(IS_AUTH_TEST GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        set(MOCK_DEFINES "-DUSE_MOCK_CRYPTO -DUSE_MOCK_SYSTEM -DUSE_MOCK_LOGGING -DUSE_MOCK_LIBMICROHTTPD -DUSE_MOCK_AUTH_SERVICE_JWT -DUSE_MOCK_API_UTILS -DUSE_MOCK_DBQUEUE -DUSE_MOCK_AUTH_CHAT_DEPS -Dlog_this=mock_log_this")
    elseif(IS_SCRIPTING_TEST GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        set(MOCK_DEFINES "-DUSE_MOCK_SYSTEM -DUSE_MOCK_LOGGING -DUSE_MOCK_LIBMICROHTTPD -DUSE_MOCK_DBQUEUE -DUSE_MOCK_GENERATE_QUERY_ID -DUSE_MOCK_AUTH_SERVICE_JWT -DUSE_MOCK_AUTH_CHAT_DEPS -Dlog_this=mock_log_this")
    elseif(IS_SCRIPTING_MAIL_NOTIFY_TEST GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        set(MOCK_DEFINES "-DUSE_MOCK_SYSTEM -DUSE_MOCK_LOGGING -DUSE_MOCK_LIBMICROHTTPD -DUSE_MOCK_DBQUEUE -DUSE_MOCK_GENERATE_QUERY_ID -DUSE_MOCK_AUTH_SERVICE_JWT -DUSE_MOCK_AUTH_CHAT_DEPS -Dlog_this=mock_log_this")
    elseif(IS_SYSTEM_JOBS_TEST GREATER -1)
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_AUTH_SERVICE_JWT")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_API_UTILS")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_SCOREBOARD_JSON")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_LIBMICROHTTPD")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_SYSTEM")
        list(APPEND MOCK_DEFINES_LIST "-DUSE_MOCK_LOGGING")
        list(APPEND MOCK_DEFINES_LIST "-Dlog_this=mock_log_this")
        set(MOCK_DEFINES ${MOCK_DEFINES_LIST})
        unset(MOCK_DEFINES_LIST)
    else()
        set(MOCK_INCLUDES "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity/mocks")
        set(MOCK_DEFINES "-DUSE_MOCK_LOGGING -DUSE_MOCK_LIBMICROHTTPD -DUSE_MOCK_SYSTEM -Dlog_this=mock_log_this")
    endif()

    # Create test source object file in the appropriate subdirectory
    get_filename_component(TEST_BASENAME ${TEST_SOURCE} NAME_WE)
    if(TEST_DIR AND NOT TEST_DIR STREQUAL ".")
        set(TEST_OUTPUT_OBJ "${CMAKE_BINARY_DIR}/unity/src/${TEST_DIR}/${TEST_BASENAME}.o")
    else()
        set(TEST_OUTPUT_OBJ "${CMAKE_BINARY_DIR}/unity/src/${TEST_BASENAME}.o")
    endif()

    # Generate project-specific include flags for Unity (same as main build)
    set(PROJECT_INCLUDE_FLAGS
        "-I${CMAKE_CURRENT_SOURCE_DIR}/.."              # Root: enables <src/...>
        "-I${CMAKE_CURRENT_SOURCE_DIR}/../src"          # Explicit src if needed
        "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests"        # Enables <unity/...>
        "-I${CMAKE_CURRENT_SOURCE_DIR}/../tests/unity"  # Enables <unity/...>
        "-I${CMAKE_CURRENT_SOURCE_DIR}"                 # Current dir
    )

    # Create custom command to compile test source file to object file
    add_custom_command(
        OUTPUT ${TEST_OUTPUT_OBJ}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${TEST_OUTPUT_DIR}
        COMMAND ${CMAKE_C_COMPILER}
            ${HYDROGEN_BASE_CFLAGS}
            -O0 -g -fno-omit-frame-pointer
            --coverage -fprofile-arcs -ftest-coverage
            -DVERSION='"${HYDROGEN_VERSION}"'
            -DRELEASE='"${HYDROGEN_RELEASE}"'
            -DBUILD_TYPE='"Coverage"'
            -DUNITY_INCLUDE_DOUBLE
            ${MOCK_DEFINES}
            -I${UNITY_FRAMEWORK_DIR}/src
            ${MOCK_INCLUDES}
            ${JANSSON_CFLAGS}
            ${MICROHTTPD_CFLAGS}
            ${WEBSOCKETS_CFLAGS}
            ${BROTLI_CFLAGS}
            ${UUID_CFLAGS}
            ${LUA_CFLAGS}
            ${MAGICKWAND_CFLAGS}
            ${ZLIB_CFLAGS}
            ${MYSQL_CFLAGS}
            ${PROJECT_INCLUDE_FLAGS}
            -c ${TEST_SOURCE} -o ${TEST_OUTPUT_OBJ}
        DEPENDS ${TEST_SOURCE}
        COMMENT "Compiling ${TEST_BASENAME} test to object file"
    )

    # Create the Unity test executable using the test object and shared library
    add_executable(${TEST_NAME} ${TEST_OUTPUT_OBJ})

    # Link with Unity static library and required libraries (excluding hydrogen.c which has main())
    target_link_libraries(${TEST_NAME}
        hydrogen_unity
        unity_framework
        unity_mocks
        unity_print_mocks
        ${HYDROGEN_BASE_LIBS}
        --coverage
        -lgcov
    )

    # Add extra link flags.
    # Auth handler tests wrap the calls those objects make. The shared Unity
    # objects keep the real symbol names; --wrap sends them to the test.
    target_link_options(${TEST_NAME} PRIVATE -Wl,--gc-sections)
    if(TEST_NAME STREQUAL "password_test_handlers")
        target_link_options(${TEST_NAME} PRIVATE
            -Wl,--wrap=api_buffer_post_data
            -Wl,--wrap=api_free_post_buffer
            -Wl,--wrap=api_parse_json_body
            -Wl,--wrap=api_send_error_and_cleanup
            -Wl,--wrap=api_send_json_response
            -Wl,--wrap=compute_password_hash
            -Wl,--wrap=execute_auth_query
            -Wl,--wrap=free_jwt_validation_result
            -Wl,--wrap=free_query_result
            -Wl,--wrap=oidc_rp_find_provider
            -Wl,--wrap=validate_jwt_from_header
            -Wl,--wrap=verify_password_and_status_code
        )
    elseif(TEST_NAME STREQUAL "renew_test_handler_branches")
        target_link_options(${TEST_NAME} PRIVATE
            -Wl,--wrap=access_token_refresh_roles
            -Wl,--wrap=api_buffer_post_data
            -Wl,--wrap=api_free_post_buffer
            -Wl,--wrap=api_get_client_ip
            -Wl,--wrap=api_parse_json_body
            -Wl,--wrap=api_send_error_and_cleanup
            -Wl,--wrap=api_send_json_response
            -Wl,--wrap=compute_token_hash
            -Wl,--wrap=create_renew_error_response
            -Wl,--wrap=create_renew_success_response
            -Wl,--wrap=extract_database_from_request_or_claims_renew
            -Wl,--wrap=extract_token_from_authorization_header
            -Wl,--wrap=free_jwt_validation_result
            -Wl,--wrap=generate_new_jwt
            -Wl,--wrap=get_jwt_validation_error_message_renew
            -Wl,--wrap=update_jwt_storage
            -Wl,--wrap=validate_token_and_extract_claims
        )
    elseif(TEST_NAME STREQUAL "tokens_test_handlers")
        target_link_options(${TEST_NAME} PRIVATE
            -Wl,--wrap=access_token_grant_clear
            -Wl,--wrap=access_token_held_roles
            -Wl,--wrap=access_token_insert
            -Wl,--wrap=access_token_issue_secret
            -Wl,--wrap=access_token_list
            -Wl,--wrap=access_token_load
            -Wl,--wrap=access_token_revoke
            -Wl,--wrap=api_buffer_post_data
            -Wl,--wrap=api_free_post_buffer
            -Wl,--wrap=api_get_client_ip
            -Wl,--wrap=api_parse_json_body
            -Wl,--wrap=api_send_error_and_cleanup
            -Wl,--wrap=api_send_json_response
            -Wl,--wrap=compute_token_hash
            -Wl,--wrap=free_account_info
            -Wl,--wrap=free_jwt_validation_result
            -Wl,--wrap=generate_jwt
            -Wl,--wrap=store_jwt
            -Wl,--wrap=validate_jwt_from_header
        )
    elseif(TEST_NAME STREQUAL "tokens_store_test_queries")
        target_link_options(${TEST_NAME} PRIVATE
            -Wl,--wrap=auth_roles_from_database
            -Wl,--wrap=compute_token_hash
            -Wl,--wrap=execute_auth_query
            -Wl,--wrap=free_query_result
        )
    endif()

    # Set output directory for test executable (place in subdirectory to match source structure)
    if(TEST_DIR AND NOT TEST_DIR STREQUAL ".")
        set(TEST_RUNTIME_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../build/unity/src/${TEST_DIR}")
    else()
        set(TEST_RUNTIME_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../build/unity/src")
    endif()

    set_target_properties(${TEST_NAME} PROPERTIES
        OUTPUT_NAME ${TEST_NAME}
        RUNTIME_OUTPUT_DIRECTORY "${TEST_RUNTIME_DIR}"
        LINKER_LANGUAGE C
    )

    # Add custom command to show build completion
    add_custom_command(TARGET ${TEST_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E echo "${GREEN}${PASS} ${BOLD}Unity test build${NORMAL} ${GREEN}completed successfully: ${TEST_NAME}${NORMAL}"
        COMMAND ${CMAKE_COMMAND} -E echo "${CYAN}${INFO} Unity test executable located in: ${CMAKE_CURRENT_SOURCE_DIR}/../build/unity/src/${NORMAL}"
        VERBATIM
    )

    # Special case: Embed payload into payload_test_process_payload_data for testing real payload processing
    if(TEST_NAME STREQUAL "payload_test_process_payload_data")
        add_custom_command(TARGET ${TEST_NAME} POST_BUILD
            COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/scripts/embed_payload.sh $<TARGET_FILE:${TEST_NAME}> ${CMAKE_CURRENT_SOURCE_DIR}/../payloads/payload.tar.br.enc
            COMMENT "Embedding payload into ${TEST_NAME} for real payload processing tests"
            VERBATIM
        )
    endif()

    # Add test to CTest
    add_test(NAME ${TEST_NAME} COMMAND ${TEST_NAME}
        WORKING_DIRECTORY ${TEST_RUNTIME_DIR}
    )
endforeach()


# Create list of all Unity test targets
set(UNITY_TEST_TARGETS "")
foreach(TEST_SOURCE ${UNITY_TEST_SOURCES})
    get_filename_component(TEST_NAME ${TEST_SOURCE} NAME_WE)
    list(APPEND UNITY_TEST_TARGETS ${TEST_NAME})
endforeach()

# Unity tests build target
add_custom_target(unity_tests
    DEPENDS ${UNITY_TEST_TARGETS}
    COMMAND ${CMAKE_COMMAND} -E echo "🛈  Building Unity tests with coverage instrumentation..."
    COMMAND ${CMAKE_COMMAND} --build ${CMAKE_CURRENT_BINARY_DIR} --target unity_objects --parallel
    COMMAND ${CMAKE_COMMAND} --build ${CMAKE_CURRENT_BINARY_DIR} --target ${UNITY_TEST_TARGETS} --parallel
    # COMMAND ${CMAKE_COMMAND} -E echo "🛈  Cleaning up Unity object files..."
    # COMMAND find ${CMAKE_BINARY_DIR}/unity/src/ -type f -name "*.o" -delete
    COMMAND ${CMAKE_COMMAND} -E echo "✅ Unity tests built successfully"
    COMMAND ${CMAKE_COMMAND} -E echo "🛈 Unity coverage files located in: ${CMAKE_CURRENT_SOURCE_DIR}/../build/unity/src/"
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    COMMENT "Building Unity tests with coverage instrumentation"
)

# Enable testing
enable_testing()

# Add tests
add_test(NAME hydrogen_basic_test
    COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/../tests/22_startup_shutdown.sh
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
)

add_test(NAME hydrogen_compilation_test
    COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/../tests/test_01_compilation.sh
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
)

add_test(NAME hydrogen_dependencies_test
    COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/../tests/test_16_library_dependencies.sh
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
)

add_test(NAME hydrogen_unity_tests
    COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/../tests/test_11_unity.sh
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
)

# Set test properties
set_tests_properties(
    hydrogen_basic_test
    hydrogen_compilation_test
    hydrogen_dependencies_test
    PROPERTIES
    TIMEOUT 300
    ENVIRONMENT "CMAKE_BUILD=1"
)