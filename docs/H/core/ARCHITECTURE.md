# Architecture Overview

## Design Philosophy

Hydrogen follows a **modular subsystem architecture** where each component is independently launchable and has well-defined dependencies. The system prioritizes:

- **Thread Safety**: All components designed for concurrent access
- **Graceful Lifecycle**: Launch/Readiness/Review and Landing/Readiness/Review phases
- **Configuration-Driven**: Behavior controlled via JSON configuration
- **Embedded Swagger**: API documentation served from payload

## High-Level Architecture

```diagram
┌─────────────────────────────────────────────────────────────┐
│                    Hydrogen Server                          │
├─────────────────────────────────────────────────────────────┤
│  ┌─────────────┐  ┌─────────────┐  ┌─────────────┐        │
│  │   Client    │  │   Client    │  │   Client    │        │
│  └──────┬──────┘  └──────┬──────┘  └──────┬──────┘        │
│         │                │                │               │
│         ▼                ▼                ▼               │
│  ┌─────────────────────────────────────────────────────┐ │
│  │              libmicrohttpd (HTTP Server)              │ │
│  │  ┌─────────────────────────────────────────────────┐ │ │
│  │  │                 API Service                       │ │ │
│  │  │  - System Endpoints                              │ │ │
│  │  │  - Conduit Query Endpoints                         │ │ │
│  │  │  - Conduit Chat Endpoints                          │ │ │
│  │  │  - Auth Endpoints                                │ │ │
│  │  │  - OIDC Endpoints                                │ │ │
│  │  └─────────────────────────────────────────────────┘ │ │
│  └─────────────────────────────────────────────────────┘ │
│                           │                                │
│                           ▼                                │
│  ┌─────────────────────────────────────────────────────┐ │
│  │              libwebsockets (WebSocket)               │ │
│  │  - Status Updates                                     │ │
│  │  - Chat Streaming                                     │ │
│  └─────────────────────────────────────────────────────┘ │
│                           │                                │
│                           ▼                                │
│  ┌─────────────────────────────────────────────────────┐ │
│  │               Database Subsystem                      │ │
│  │  ┌─────────────────────────────────────────────────┐ │ │
│  │  │              Queue Managers (DQM)                  │ │ │
│  │  │  - cache, slow, medium, fast queues per database   │ │ │
│  │  │  - Intelligent queue selection                     │ │ │
│  │  └─────────────────────────────────────────────────┘ │ │
│  │  ┌─────────────────────────────────────────────────┐ │ │
│  │  │              Query Table Cache (QTC)               │ │ │
│  │  │  - Pre-defined queries loaded at bootstrap         │ │ │
│  │  └─────────────────────────────────────────────────┘ │ │
│  └─────────────────────────────────────────────────────┘ │
│                           │                                │
│                           ▼                                │
│  ┌─────────────────────────────────────────────────────┐ │
│  │         External Database Engines (7 total)           │ │
│  │  PostgreSQL, MySQL, SQLite, DB2, MariaDB,            │ │
│  │  CockroachDB, YugabyteDB                              │ │
│  └─────────────────────────────────────────────────────┘ │
└─────────────────────────────────────────────────────────────┘
```

## Subsystem Lifecycle

### Launch Phases (Startup)

1. **Readiness**: Check prerequisites and dependencies
2. **Plan**: Prepare configuration and state
3. **Launch**: Initialize subsystem
4. **Review**: Verify successful startup

Each subsystem has its own `launch_<subsystem>.c` and `landing_<subsystem>.c` files.

### Launch Order (Critical Dependencies)

```dependencies
1. Registry     - Subsystem coordination
2. Payload      - Configuration/payloads need early init
3. Threads      - Thread management
4. Network      - Network interfaces
5. Database     - Needs network
6. Logging      - All subsystems log
7. WebServer    - HTTP server
8. API          - REST endpoints
9. Swagger      - API docs
10. WebSocket   - Real-time comms
11. Terminal     - Terminal interface
12. mDNS Server  - Service discovery
13. mDNS Client  - Service discovery
14. MailRelay    - Email notifications
15. Print        - 3D printing
16. Resources    - Resource management
17. OIDC         - Authentication
18. Notify       - Notifications
19. Mirage       - Proxy services
```

## Core Patterns

### 1. Registry Pattern

All subsystems register with the central registry:

```c
// Register a subsystem
 SubsystemRegistry* reg = subsystem_registry_get_or_create("MySubsystem");
reg->launch_func = launch_my_subsystem;
reg->landing_func = landing_my_subsystem;
```

Check subsystem state:

```c
bool is_running = is_subsystem_running_by_name("Database");
```

### 2. Configuration Pattern

JSON-based configuration with string fallbacks:

```c
// In src/config/*.c files
config_database.enabled = true;
config_database.port = get_json_int(config, "port", 5000);
config_database.max_connections = get_json_int(config, "max_connections", 100);
```

### 3. Queue Pattern

Thread-safe FIFO queues for inter-component communication:

```c
// Submit work to database queue
DatabaseQueue* queue = get_queue_for_database("DemoDB", QUEUE_TYPE_MEDIUM);
database_queue_submit_query(queue, query_id, sql, params, timeout);
```

### 4. Cache Pattern

Query Table Cache (QTC) and Chat Engine Cache (CEC):

- Loaded from database during bootstrap
- Thread-safe read-write locks for access
- Named-to-positional parameter conversion at runtime

## Communication Flow

### REST API Flow

```flow
HTTP Request → api_service.c → endpoint handler → database/query → QTC lookup → DQM selection → Database engine → JSON response
```

### WebSocket Chat Flow

```flow
WS Message → handle_chat_message() → Engine Cache lookup → CURL multi → AI Provider → Stream chunks → LWS writable callback → Client
```

### Authentication Flow

```flow
Login → JWT creation (auth_service_jwt.c) → Database from claims → Query execution → Token in response
```

## File Organization Conventions

- **One subsystem per folder**: `src/websocket/`, `src/database/`, etc.
- **Header files grouped**: System includes, third-party, local includes
- **Forward declarations**: `config_forward.h`
- **Launch/Landing pairs**: One for startup, one for shutdown
- **Configuration files**: One per subsystem in `src/config/`

## Related Documentation

- [Subsystems Documentation](/docs/H/core/subsystems/README.md) - Individual subsystem details
- [Launch System Architecture](/docs/H/core/reference/launch_system_architecture.md) - Lifecycle details
- [Configuration Guide](/docs/H/core/configuration.md) - Configuration patterns
- [Developer Onboarding](/docs/H/core/developer_onboarding.md) - Code navigation