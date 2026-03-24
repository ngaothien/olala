# Olala — Software Architecture & Detail Design

**Version**: 1.1  
**Date**: 2026-03-23  
**License**: MIT  
**Status**: Phase 1 ✅ Phase 2 ✅ (21 source files, 4.4MB binary)

---

## Table of Contents

1. [Purpose & Objectives](#1-purpose--objectives)
2. [Constraints](#2-constraints)
3. [Design Rules & Principles](#3-design-rules--principles)
4. [System Overview](#4-system-overview)
5. [Architecture Design](#5-architecture-design)
6. [Module Detail Design](#6-module-detail-design)
7. [Data Flow & Sequence Diagrams](#7-data-flow--sequence-diagrams)
8. [API Specification](#8-api-specification)
9. [CLI Specification](#9-cli-specification)
10. [Internal Data Structures](#10-internal-data-structures)
11. [Error Handling](#11-error-handling)
12. [Security Considerations](#12-security-considerations)
13. [Project Structure](#13-project-structure)
14. [Build System](#14-build-system)
15. [Development Phases](#15-development-phases)

---

## 1. Purpose & Objectives

### 1.1 Purpose

Olala is an open-source platform that enables setting up, managing, and running Large Language Models (LLMs) locally. Written entirely in C/C++ with absolutely optimized performance:

- **CLI tool** — interact directly with LLMs via terminal
- **Local API server** — OpenAI-compatible REST API for agentic workflows
- **Model management** — automatically download, store, and manage GGUF models
- **Advanced features** — RAG, Embedding, Function Calling, Multi-model, Vision, LoRA

### 1.2 Objectives

| ID | Objective | Measurable Criteria |
|----|-----------|---------------------|
| O1 | Zero-dependency runtime | Single binary, no Python/Node.js required |
| O2 | Optimal performance | Inference tokens/s >= llama.cpp native |
| O3 | OpenAI API compatible | OpenAI SDK works without modification |
| O4 | Cross-platform | macOS (ARM/x86), Linux (x86/ARM), Windows |
| O5 | Developer-friendly | Intuitive CLI, setup in < 3 steps |
| O6 | Extensible | Pluggable backend, vector store, tools |

### 1.3 Scope

**In scope (MVP)**:
- Single/multi-model inference (GGUF format)
- CLI + Local HTTP API server
- HuggingFace model download + local loading
- Embedding generation + RAG pipeline
- Function calling, LoRA adapters, Vision models
- Custom model registry/marketplace

**Out of scope**:
- Model quantization (FP16 → GGUF)
- Training / Fine-tuning
- Distributed inference (multi-node)
- Web UI / Desktop GUI

---

## 2. Constraints

### 2.1 Technical Constraints

| ID | Constraint | Rationale |
|----|------------|-----------|
| TC1 | **C17 / C++17** only | Maximum performance, no GC |
| TC2 | **Zero external deps** | Binary self-contained |
| TC3 | **GGUF only** | Focus on 1 format, deep optimization |
| TC4 | **Makefile** build system | Simple, cross-platform |
| TC5 | **Model must fit RAM/VRAM** | No disk offloading |
| TC6 | **Single process** | Multi-threaded, 1 process |

### 2.2 Platform Constraints

| Platform | Compiler | GPU Backend | Network I/O |
|----------|----------|-------------|-------------|
| macOS ARM64 | clang | Metal | kqueue |
| macOS x86_64 | clang | — | kqueue |
| Linux x86_64 | gcc/clang | CUDA, ROCm, Vulkan | epoll |
| Linux ARM64 | gcc/clang | CUDA (Jetson) | epoll |
| Windows x86_64 | MSVC/MinGW | CUDA | IOCP / select |

### 2.3 Resource Requirements

| Resource | Minimum | Recommended |
|----------|---------|-------------|
| RAM | 4 GB | 16 GB+ |
| Disk | 500 MB | 50 GB+ |
| CPU | 4 cores | 8+ cores |
| GPU | 4 GB VRAM (optional) | 8+ GB VRAM |

---

## 3. Design Rules & Principles

### 3.1 Core Rules

| ID | Rule | Description |
|----|------|-------------|
| R1 | **No malloc in hot paths** | Pre-allocate buffers, `malloc` only at init |
| R2 | **Error codes, not exceptions** | Return `int` error code, C++ exceptions = backend only |
| R3 | **Opaque types** | Public API only exposes opaque pointers |
| R4 | **Thread safety** | Shared state protected: mutex/rwlock |
| R5 | **UTF-8 everywhere** | All strings are UTF-8 |
| R6 | **Fail fast** | Validate input immediately, return error before starting |
| R7 | **Zero-copy** | `mmap` for models, string views instead of copy |
| R8 | **Backward compatible** | No breaking changes between minor versions |

### 3.2 Coding Standards

```
Naming:     snake_case (functions/vars), UPPER_CASE (macros/constants)
Prefix:     olala_ (public API), ol_ (internal)
Headers:    Include guards (#ifndef), forward declarations
Memory:     Clear ownership — whoever allocates, frees
Comments:   Doxygen-style for public API
Line width: 120 characters max
Indent:     4 spaces, no tabs
```

### 3.3 Design Principles

```mermaid
mindmap
  root((Olala Design))
    Performance First
      Zero-copy IO
      Pre-allocated buffers
      Lock-free queues
      SIMD paths via ggml
    Modularity
      Pluggable backends
      Pluggable vector stores
      Clean interfaces
    Simplicity
      Single binary
      Minimal config
      Sensible defaults
    Reliability
      Graceful degradation
      Resource limits
      Health checks
      Structured logging
```

---

## 4. System Overview

### 4.1 High-Level Architecture

```mermaid
graph TB
    subgraph "External"
        USER["User / Developer"]
        AGENT["AI Agent / Workflow"]
        HF["HuggingFace Hub"]
    end

    subgraph "Olala Process"
        direction TB
        CLI["CLI Interface"]
        API["HTTP API Server<br/>:11434"]
        CORE["Olala Core Engine"]
        BE["Backend Layer<br/>(llama.cpp)"]
    end

    subgraph "Storage"
        MODELS["~/.olala/models/"]
        DB["~/.olala/registry.db"]
        VECTORS["~/.olala/vectors/"]
        CONFIG["~/.olala/config.toml"]
    end

    subgraph "Hardware"
        CPU["CPU"]
        GPU["GPU"]
    end

    USER -->|"terminal"| CLI
    AGENT -->|"HTTP"| API
    CLI --> CORE
    API --> CORE
    CORE --> BE
    CORE -->|"download"| HF
    BE --> CPU & GPU
    CORE --> MODELS & DB & VECTORS
    CORE -->|"read"| CONFIG
```

### 4.2 Process Model

```
┌──────────────────────────────────────────────────────────┐
│                     olala (single process)                │
│                                                          │
│  Main Thread                                             │
│  ├── CLI Parser (if CLI mode)                            │
│  ├── API Server Event Loop (if serve mode)              │
│  │   ├── Accept Thread                                   │
│  │   └── Worker Threads (N = CPU cores)                 │
│  │       ├── HTTP Request Handler                        │
│  │       └── Inference Request → Backend Thread Pool    │
│  │                                                       │
│  ├── Model Manager                                       │
│  │   ├── Model Loading Thread                           │
│  │   └── Memory Monitor Thread                          │
│  │                                                       │
│  └── Background Tasks                                    │
│      ├── Download Thread (HF pulls)                     │
│      └── RAG Indexing Thread                            │
└──────────────────────────────────────────────────────────┘
```

### 4.3 Data Directory Layout

```
~/.olala/
├── config.toml              # Global configuration
├── registry.db              # SQLite — model metadata
├── models/
│   ├── manifests/           # Model manifests (olala.json)
│   │   └── llama3-8b/
│   │       └── olala.json
│   └── blobs/               # Actual GGUF files
│       ├── sha256-abcdef...
│       └── sha256-123456...
├── vectors/                 # RAG vector indices
│   └── <index-name>/
│       ├── index.bin
│       └── metadata.json
├── lora/                    # LoRA adapters
│   └── <adapter-name>.gguf
└── logs/
    └── olala.log
```

---

## 5. Architecture Design

### 5.1 Layer Architecture

```mermaid
graph TB
    subgraph "Layer 1: Interface"
        CLI_L["CLI Module<br/>src/cli/"]
        API_L["HTTP API Module<br/>src/api/"]
    end

    subgraph "Layer 2: Core"
        MM["Model Manager<br/>model_manager.h/c"]
        POOL["Thread Pool<br/>threadpool.h/c"]
    end

    subgraph "Layer 3: Backend (Pluggable)"
        BI["Backend Interface<br/>backend.h"]
        BL["backend_llama.c"]
    end

    subgraph "Layer 4: Infrastructure"
        LOG_I["Logger<br/>log.h/c"]
        CFG["Config<br/>config.h/c"]
        REG["Registry<br/>registry.h/c"]
        HTTP_C["HTTP Client<br/>http_client.h/c"]
        JSON_I["JSON Parser<br/>json.h/c"]
        STR["Strings<br/>strings.h/c"]
        PLAT["Platform<br/>platform.h/c"]
        PROG["Progress<br/>progress.h/c"]
    end

    CLI_L & API_L --> MM & POOL
    MM --> BI --> BL
    BL -->|"links"| LLAMA_LIB["libllama.a + libggml*.a"]

    style BI stroke:#ff6,stroke-width:3px
    style LLAMA_LIB stroke:#6f6,stroke-width:2px
```

### 5.2 Component Dependency Matrix

| Component | Depends On | Depended By |
|-----------|------------|-------------|
| CLI (`cli.h/c`) | Config, Model Manager, Backend | — |
| API Server (`server.h/c`) | Config, JSON, Platform | Handlers |
| API Handlers (`handlers.h/c`) | Server, Model Manager, JSON | cmd_serve |
| Model Manager (`model_manager.h/c`) | Backend Interface, Logger | CLI, API |
| Backend Interface (`backend.h`) | — (abstract) | Model Manager |
| backend_llama (`backend_llama.c`) | libllama.a, Backend Interface | — |
| Thread Pool (`threadpool.h/c`) | Platform | Model Manager |
| Config (`config.h/c`) | JSON | All |
| Registry (`registry.h/c`) | Platform | CLI |
| JSON (`json.h/c`) | — | Config, API, Handlers |
| HTTP Client (`http_client.h/c`) | Platform | cmd_pull |

### 5.3 Backend Pluggable Interface

```mermaid
classDiagram
    class olala_backend {
        <<interface>>
        +name: char*
        +version: char*
        +priv: void*
        +init(config) int
        +free() void
        +load_model(path, params) void*
        +unload_model(model) void
        +generate(model, params, callback) int
        +embed(model, texts, out) int
        +apply_lora(model, path, scale) int
        +get_model_info(model) olala_model_info
    }

    class backend_llama {
        -llama_model* model
        -llama_context* ctx
        -llama_vocab* vocab
        +init() int
        +load_model() void*
        +generate() int
        +embed() int
    }

    class future_backend {
        <<future>>
        +custom inference engine
    }

    olala_backend <|.. backend_llama : implements
    olala_backend <|.. future_backend : implements
```

**Interface Definition** (`src/backend/backend.h`):

```c
typedef bool (*olala_token_callback)(const char *text, int token_id, void *userdata);

typedef struct olala_backend {
    const char *name;           // "llama", "custom", etc.
    const char *version;
    void       *priv;           // Backend-private state

    // Lifecycle
    int   (*init)(struct olala_backend *self, const char *config);
    void  (*free)(struct olala_backend *self);

    // Model management
    void *(*load_model)(struct olala_backend *self,
                        const char *path,
                        const olala_model_params *params);
    void  (*unload_model)(struct olala_backend *self, void *model);

    // Inference
    int   (*generate)(struct olala_backend *self, void *model,
                      const olala_generate_params *params,
                      olala_token_callback cb, void *cb_userdata);

    // Embeddings
    int   (*embed)(struct olala_backend *self, void *model,
                   const char **texts, int n_texts,
                   float **out_embeddings, int *out_n_dims);

    // LoRA
    int   (*apply_lora)(struct olala_backend *self, void *model,
                        const char *lora_path, float scale);

    // Info
    int   (*get_model_info)(struct olala_backend *self, void *model,
                            olala_model_info *out);
} olala_backend;
```

---

## 6. Module Detail Design

### 6.1 CLI Module (`src/cli/`)

**Files**: `cli.h`, `cli.c`, `cmd_run.c`, `cmd_serve.c`, `cmd_pull.c`, `cmd_list.c`, `cmd_info.c`, `cmd_rm.c`, `cmd_embed.c`

**Application Context**:
```c
typedef struct ol_app {
    ol_config        config;
    ol_logger        logger;
    ol_model_manager model_manager;
    olala_backend   *backend;
    volatile int     running;
} ol_app;
```

**Command Flow**:
```mermaid
flowchart LR
    INPUT["argv"] --> PARSE["Parse Command"]
    PARSE --> VALIDATE["Validate Args"]
    VALIDATE -->|"invalid"| HELP["Print Help + Exit 1"]
    VALIDATE -->|"valid"| DISPATCH["Dispatch Handler"]
    DISPATCH --> SERVICE["ol_cmd_* Handler"]
    SERVICE --> OUTPUT["stdout / stderr"]
```

**Commands**:

| Command | File | Status | Description |
|---------|------|--------|-------------|
| `run <model>` | `cmd_run.c` | ✅ | Interactive chat with GGUF model |
| `serve` | `cmd_serve.c` | ✅ | Start API server (8 routes) |
| `pull <model>` | `cmd_pull.c` | ✅ | Download from HuggingFace |
| `list` | `cmd_list.c` | ✅ | List loaded models |
| `info <model>` | `cmd_info.c` | ✅ | Model details |
| `rm <model>` | `cmd_rm.c` | ✅ | Remove model |
| `embed <model>` | `cmd_embed.c` | 🔜 | Embedding (Phase 3) |

---

### 6.2 HTTP API Server (`src/api/`)

**Files**: `server.h`, `server.c`, `handlers.h`, `handlers.c`

**Design**: HTTP/1.1 server, hand-written parser, route matching with path params.

```c
// Core structures (server.h)
typedef struct ol_http_request {
    ol_http_method  method;          // GET, POST, DELETE, etc.
    char            path[512];       // e.g., "/v1/chat/completions"
    char            query[512];      // Query string
    ol_header       headers[64];
    int             n_headers;
    char           *body;            // Points into receive buffer (zero-copy)
    size_t          body_len;
    char            path_params[4][128]; // e.g., {id} in /v1/models/{id}
    int             n_path_params;
} ol_http_request;

typedef struct ol_http_response {
    int             fd;
    int             status;
    bool            headers_sent;
    bool            streaming;       // SSE mode
} ol_http_response;
```

**Server Features**:
- Route registration with pattern matching (`/v1/models/{id}`)
- CORS preflight handling (OPTIONS)
- SSE streaming (Server-Sent Events) for token streaming
- TCP_NODELAY for low-latency output
- Signal handling (SIGINT/SIGTERM) for graceful shutdown

**Request Processing**:
```mermaid
sequenceDiagram
    participant C as Client
    participant S as Server
    participant R as Route Matcher
    participant H as Handler
    participant B as Backend

    C->>S: HTTP Request
    S->>S: Parse HTTP (method, path, headers, body)
    S->>R: Match route pattern

    alt CORS preflight
        S-->>C: 204 + CORS headers
    else Route found
        R->>H: Call handler(req, resp, ctx)
        alt Streaming SSE
            H->>B: generate(params, token_cb)
            loop Each token
                B-->>H: token callback
                H-->>C: data: {choices delta}
            end
            H-->>C: data: [DONE]
        else Non-streaming
            H->>B: generate(params, token_cb)
            B-->>H: complete
            H-->>C: JSON response
        end
    else Route not found
        S-->>C: 404 JSON error
    end
```

---

### 6.3 Model Manager (`src/core/model_manager.h/c`)

**Design**: Multi-model slot manager with LRU eviction, thread-safe operations.

```c
#define OL_MAX_MODELS 16

typedef enum ol_model_state {
    OL_MODEL_UNLOADED = 0,
    OL_MODEL_LOADING,
    OL_MODEL_READY,
    OL_MODEL_GENERATING,
    OL_MODEL_UNLOADING,
    OL_MODEL_ERROR,
} ol_model_state;

typedef struct ol_model_slot {
    char                id[64];
    char                path[512];
    olala_model_params  params;
    olala_model_info    info;
    void               *backend_handle;
    size_t              ram_usage;
    size_t              vram_usage;
    int                 n_active_reqs;
    ol_model_state      state;
    pthread_mutex_t     lock;
    uint64_t            total_tokens;
    uint64_t            total_requests;
    time_t              last_used;
} ol_model_slot;
```

**State Machine**:
```mermaid
stateDiagram-v2
    [*] --> Unloaded
    Unloaded --> Loading: load_model
    Loading --> Ready: success
    Loading --> Error: failure
    Ready --> Generating: generate
    Generating --> Ready: complete
    Ready --> Unloading: unload or OOM eviction
    Unloading --> Unloaded: done
    Error --> Unloaded: cleanup
    Ready --> Ready: apply_lora
```

**API**:

| Function | Description |
|----------|-------------|
| `ol_mm_init(mm, backend, logger)` | Initialize manager |
| `ol_mm_load(mm, id, path, params)` | Load model into slot |
| `ol_mm_unload(mm, id)` | Unload model |
| `ol_mm_find(mm, id)` | Find slot by ID |
| `ol_mm_generate(mm, id, params, cb)` | Generate text |
| `ol_mm_embed(mm, id, texts, n, out)` | Embeddings |
| `ol_mm_list(mm, out, n_out)` | List all slots |

---

### 6.4 Backend — llama.cpp (`src/backend/backend_llama.c`)

**Integration**: wraps llama.cpp as static library via pluggable `olala_backend` interface.

**Key API usage** (latest llama.cpp):
```c
// Tokenization: uses vocab-based API
const llama_vocab *vocab = llama_model_get_vocab(model);
int n_tokens = llama_tokenize(vocab, text, len, tokens, max, true, true);

// Batch management: manual struct manipulation
batch.token[i]  = tokens[i];
batch.pos[i]    = i;
batch.seq_id[i] = &seq_id;
batch.logits[i] = (i == n_tokens - 1);
batch.n_tokens  = n_tokens;

// KV cache: llama_memory_clear (not llama_kv_cache_clear)
llama_memory_clear(ctx, true);

// Token to text
char buf[128];
llama_token_to_piece(vocab, token, buf, sizeof(buf), 0, true);
```

**Libraries linked** (9 static libs):
- `libllama.a` — Core inference
- `libcommon.a` — Common utilities
- `libggml.a`, `libggml-base.a`, `libggml-cpu.a` — Tensor operations
- `libggml-metal.a` — Metal GPU backend (macOS ARM)
- `libggml-blas.a` — BLAS acceleration

---

### 6.5 Infrastructure Modules

| Module | Files | Description |
|--------|-------|-------------|
| **Logger** | `core/log.h/c` | ANSI color output, log levels (DEBUG→ERROR) |
| **Config** | `core/config.h/c` | TOML parsing, sensible defaults |
| **Thread Pool** | `core/threadpool.h/c` | Task queue, worker threads |
| **JSON** | `util/json.h/c` | Recursive descent parser + writer (key-value helpers) |
| **Strings** | `util/strings.h/c` | String views, trim, split, case conversion |
| **Platform** | `util/platform.h/c` | CPU count, RAM info, terminal width, mkdir -p |
| **Progress** | `util/progress.h/c` | Terminal progress bar with ETA |
| **HTTP Client** | `util/http_client.h/c` | curl subprocess for downloads |
| **Registry** | `registry/registry.h/c` | Model database (SQLite planned) |

---

### 6.6 RAG Engine (`src/rag/`) — Phase 3

```mermaid
flowchart TB
    subgraph "Ingest Pipeline"
        DOC["Document"] --> CHUNK["Chunker"]
        CHUNK --> EMB_I["Embed Chunks"]
        EMB_I --> STORE["Vector Store (HNSW)"]
    end

    subgraph "Query Pipeline"
        QUERY["User Query"] --> EMB_Q["Embed Query"]
        EMB_Q --> SEARCH["kNN Search"]
        SEARCH --> AUGMENT["Augment Prompt"]
        AUGMENT --> LLM["LLM Generate"]
        LLM --> ANSWER["Response"]
        STORE -.->|"search"| SEARCH
    end
```

### 6.7 Function Calling (`src/tools/`) — Phase 5

```mermaid
flowchart LR
    REQ["API Request + tools"] --> GRAMMAR["Build JSON Grammar"]
    GRAMMAR --> GEN["Constrained Generation"]
    GEN --> VALIDATE["Validate Output"]
    VALIDATE -->|"valid"| RESP["tool_calls response"]
    VALIDATE -->|"invalid"| RETRY["Retry (max 3)"]
    RETRY --> GEN
```

---

## 7. Data Flow & Sequence Diagrams

### 7.1 Chat Completion (Full Flow)

```mermaid
sequenceDiagram
    participant C as Client
    participant API as API Server
    participant H as Handler
    participant MM as Model Manager
    participant BE as Backend (llama.cpp)

    C->>API: POST /v1/chat/completions
    Note over C,API: {model, messages, stream}

    API->>API: Parse HTTP + JSON
    API->>H: Route → ol_handle_chat_completions

    H->>H: Extract messages → build prompt
    H->>MM: ol_mm_find(model_id)

    alt Model not loaded
        H-->>C: 404 "Model not loaded"
    end

    H->>MM: ol_mm_generate(model, params, token_cb)

    alt Streaming (stream=true)
        H->>C: SSE headers (text/event-stream)
        loop Each token
            BE-->>H: token_callback(text)
            H-->>C: data: {"choices":[{"delta":{"content":"..."}}]}
        end
        H-->>C: data: {"choices":[{"delta":{},"finish_reason":"stop"}]}
        H-->>C: data: [DONE]
    else Non-streaming
        loop Tokens
            BE-->>H: accumulate in buffer
        end
        H-->>C: {"choices":[{"message":{"content":"..."}}],"usage":{...}}
    end
```

### 7.2 Model Pull Flow

```mermaid
sequenceDiagram
    participant U as User
    participant CLI as olala pull
    participant HF as HuggingFace
    participant FS as File System

    U->>CLI: olala pull repo/model
    CLI->>CLI: Select GGUF file (Q4_K_M default)
    CLI->>CLI: Build URL: huggingface.co/repo/resolve/main/file

    CLI->>FS: Check ~/.olala/models/
    alt Already exists
        CLI-->>U: "Model already exists"
    else New download
        CLI->>FS: ol_mkdirs(models_dir)
        CLI->>HF: curl download with progress
        loop Download chunks
            HF-->>FS: Write to file
            CLI-->>U: Progress bar update
        end
        CLI->>FS: Verify size > 0
        CLI-->>U: "✓ Downloaded (X.X GB)"
    end
```

---

## 8. API Specification

### 8.1 Endpoints Summary

| Method | Endpoint | Status | Description |
|--------|----------|--------|-------------|
| GET | `/health` | ✅ | `{"status":"ok"}` |
| GET | `/v1/models` | ✅ | List loaded models (OpenAI format) |
| POST | `/v1/models/load` | ✅ | Load model: `{model, path, n_ctx, n_gpu_layers}` |
| GET | `/v1/models/{id}` | ✅ | Model details |
| DELETE | `/v1/models/{id}` | ✅ | Unload model |
| POST | `/v1/chat/completions` | ✅ | Chat (SSE stream + non-stream) |
| POST | `/v1/completions` | 🔜 | Text completion |
| POST | `/v1/embeddings` | 🔜 | Embedding generation (Phase 3) |
| POST | `/v1/rag/ingest` | 🔜 | RAG document ingestion (Phase 3) |
| POST | `/v1/rag/query` | 🔜 | RAG-augmented query (Phase 3) |

### 8.2 `POST /v1/chat/completions`

**Input**:
```json
{
    "model": "string (required)",
    "messages": [
        { "role": "system|user|assistant", "content": "string" }
    ],
    "temperature": "float (default: 0.7)",
    "top_p": "float (default: 0.9)",
    "max_tokens": "int (default: 2048)",
    "stream": "bool (default: false)",
    "stop": "string|array (optional)",
    "seed": "int (optional)"
}
```

**Output (non-streaming)**:
```json
{
    "id": "chatcmpl-abc123",
    "object": "chat.completion",
    "created": 1711152000,
    "model": "llama3-8b",
    "choices": [{
        "index": 0,
        "message": { "role": "assistant", "content": "Response text" },
        "finish_reason": "stop"
    }],
    "usage": {
        "completion_tokens": 256,
        "total_tokens": 384
    }
}
```

**Output (streaming SSE)**:
```
data: {"id":"chatcmpl-abc","choices":[{"delta":{"content":"Hello"},"finish_reason":null}]}

data: {"id":"chatcmpl-abc","choices":[{"delta":{},"finish_reason":"stop"}]}

data: [DONE]
```

### 8.3 `POST /v1/models/load`

**Input**:
```json
{
    "model": "string (required) — model ID",
    "path": "string (required) — GGUF file path",
    "n_ctx": "int (default: 2048)",
    "n_gpu_layers": "int (default: auto)",
    "n_threads": "int (default: auto)"
}
```

**Output**: `{"status":"loaded","model":"llama3"}`

### 8.4 `GET /v1/models`

**Output**:
```json
{
    "object": "list",
    "data": [{
        "id": "llama3-8b",
        "object": "model",
        "created": 1711152000,
        "owned_by": "local",
        "metadata": {
            "arch": "llama",
            "quantization": "Q4_K_M",
            "parameters": 8000000000,
            "context_length": 8192,
            "embedding_dims": 4096
        }
    }]
}
```

### 8.5 Error Response

```json
{
    "error": {
        "message": "Human-readable description",
        "type": "error",
        "code": 400
    }
}
```

| HTTP | When |
|------|------|
| 400 | Invalid JSON, missing fields |
| 404 | Model not found |
| 500 | Backend inference error |
| 501 | Feature not implemented |

---

## 9. CLI Specification

### 9.1 `olala run <model> [options]`

```
Options:
  --ctx <n>       Context size (default: 2048)
  --temp <f>      Temperature (default: 0.7)
  --top-p <f>     Top-p sampling (default: 0.9)
  --gpu <n>       GPU layers (-1=auto, 0=CPU only)
  --threads <n>   CPU threads (default: auto)
  --system <text> System prompt

Output (interactive):
  Loading model.gguf... done (2.3s)
  >>> Hello!
  Hi there! How can I help?
  >>> /exit
  Bye!
```

### 9.2 `olala serve [options]`

```
Options:
  --host, -H <host>    Bind address (default: 127.0.0.1)
  --port, -p <port>    Listen port (default: 11434)

Output:
  ┌─────────────────────────────────────────────┐
  │  olala API Server v0.1.0                    │
  │  Listening: http://127.0.0.1:11434          │
  │  Ctrl+C to stop                             │
  └─────────────────────────────────────────────┘
```

### 9.3 `olala pull <repo/model> [options]`

```
Options:
  -f, --file <name>    Specific GGUF filename

Output:
  Pulling repo/model.Q4_K_M.gguf
  URL: https://huggingface.co/repo/resolve/main/file.gguf
  Destination: ~/.olala/models/file.gguf
  [████████████████████] 100.0%
  ✓ Downloaded: file.gguf (4.9 GB)
```

### 9.4 `olala list`

```
Output:
  No models loaded.
  Use 'olala run <path-to-gguf>' to load a model.
```

### 9.5 `olala info <model>`

```
Output:
  Model:         llama3-8b
  Architecture:  llama
  Parameters:    8.03B
  Quantization:  Q4_K_M
  Context:       8192
  File Size:     4.92 GB
```

---

## 10. Internal Data Structures

### 10.1 Configuration (`~/.olala/config.toml`)

```toml
[general]
models_dir = "~/.olala/models"
log_level = "info"

[server]
host = "127.0.0.1"
port = 11434

[inference]
default_ctx = 2048
default_threads = 0            # 0 = auto
default_gpu_layers = -1        # -1 = auto
default_temp = 0.7
default_top_p = 0.9
default_max_tokens = 2048
```

### 10.2 Config Struct (`src/core/config.h`)

```c
typedef struct ol_config {
    char    config_path[512];
    char    models_dir[512];
    char    log_file[512];
    int     log_level;
    char    host[64];
    int     port;
    int     default_ctx;
    int     default_threads;
    int     default_gpu_layers;
    float   default_temp;
    float   default_top_p;
    int     default_max_tokens;
} ol_config;
```

### 10.3 Public API Types (`include/olala.h`)

```c
typedef struct olala_model_params {
    int     n_ctx;
    int     n_gpu_layers;
    int     n_threads;
    bool    use_mmap;
    bool    use_mlock;
    int     n_batch;
    bool    flash_attn;
} olala_model_params;

typedef struct olala_generate_params {
    const char *prompt;
    int         max_tokens;
    float       temperature;
    float       top_p;
    int         top_k;
    float       repeat_penalty;
    const char **stop;
    int         seed;
} olala_generate_params;

typedef struct olala_model_info {
    char    name[128];
    char    arch[64];
    int64_t n_params;
    int     n_ctx_train;
    int     n_embd;
    int     n_layers;
    int     n_heads;
    char    quantization[16];
    size_t  size_bytes;
    bool    supports_vision;
    bool    supports_embedding;
} olala_model_info;
```

### 10.4 Registry Database Schema (SQLite — planned)

```sql
CREATE TABLE models (
    id              TEXT PRIMARY KEY,
    name            TEXT NOT NULL,
    source          TEXT,
    quantization    TEXT,
    blob_path       TEXT NOT NULL,
    sha256          TEXT,
    size_bytes      INTEGER,
    context_length  INTEGER,
    capabilities    TEXT,     -- JSON array
    created_at      TEXT DEFAULT (datetime('now')),
    last_used       TEXT,
    use_count       INTEGER DEFAULT 0
);
```

---

## 11. Error Handling

### 11.1 Error Codes (`include/olala.h`)

```c
typedef enum ol_error {
    OL_OK                    = 0,

    /* General (1-99) */
    OL_ERR_INVALID_PARAM     = 1,
    OL_ERR_OUT_OF_MEMORY     = 2,
    OL_ERR_IO                = 3,
    OL_ERR_NOT_FOUND         = 4,
    OL_ERR_TIMEOUT           = 5,
    OL_ERR_NOT_SUPPORTED     = 6,

    /* CLI (100-199) */
    OL_ERR_UNKNOWN_CMD       = 100,
    OL_ERR_MISSING_ARG       = 101,

    /* API (200-299) */
    OL_ERR_BIND_FAILED       = 200,

    /* Backend (300-399) */
    OL_ERR_MODEL_LOAD        = 300,
    OL_ERR_INFERENCE         = 302,
    OL_ERR_CONTEXT_EXCEEDED  = 303,

    /* Registry (400-499) */
    OL_ERR_DOWNLOAD          = 400,
    OL_ERR_NETWORK           = 402,

    /* RAG (500-599) */
    OL_ERR_INDEX_NOT_FOUND   = 500,
    OL_ERR_EMBEDDING_FAILED  = 502,
} ol_error;
```

### 11.2 Error Propagation

```
Layer 1 (CLI/API)  → Display user-friendly message, set exit code / HTTP status
Layer 2 (Core)     → Return error codes, set thread-local detail
Layer 3 (Backend)  → Catch llama.cpp errors, map to ol_error
Layer 4 (Infra)    → Return raw error codes with errno context
```

---

## 12. Security Considerations

| Concern | Mitigation |
|---------|------------|
| API exposure | Bind `127.0.0.1` by default |
| Path traversal | Canonicalize paths, reject `..` |
| Request body DoS | Content-length limit (64KB read buffer) |
| Memory exhaustion | Configurable per-model memory budget, LRU eviction |
| GGUF integrity | SHA256 verification after download |
| Concurrent flooding | Max 256 client connections |
| TLS | Not supported — recommend reverse proxy for non-local |

---

## 13. Project Structure

```
olala/
├── llama.cpp/                       # Git submodule — inference backend
├── include/
│   └── olala.h                      # Public C API (error codes, params, types)
├── src/
│   ├── main.c                       # Entry point + error utilities
│   ├── api/
│   │   ├── server.h / server.c      # HTTP/1.1 server (route matching, SSE)
│   │   └── handlers.h / handlers.c  # OpenAI-compatible handlers
│   ├── backend/
│   │   ├── backend.h                # Pluggable backend interface
│   │   └── backend_llama.c          # llama.cpp integration
│   ├── cli/
│   │   ├── cli.h / cli.c            # CLI parser & dispatcher
│   │   ├── cmd_run.c                # Interactive chat
│   │   ├── cmd_serve.c              # API server startup
│   │   ├── cmd_pull.c               # HuggingFace downloader
│   │   ├── cmd_list.c               # List models
│   │   ├── cmd_info.c               # Model info
│   │   ├── cmd_rm.c                 # Remove model
│   │   └── cmd_embed.c              # Embeddings (Phase 3)
│   ├── core/
│   │   ├── config.h / config.c      # Configuration manager
│   │   ├── log.h / log.c            # Structured logger
│   │   ├── model_manager.h / model_manager.c  # Multi-model lifecycle
│   │   └── threadpool.h / threadpool.c        # Thread pool
│   ├── registry/
│   │   └── registry.h / registry.c  # Model database (stub)
│   └── util/
│       ├── json.h / json.c          # JSON parser/writer
│       ├── strings.h / strings.c    # String utilities
│       ├── platform.h / platform.c  # OS abstractions (CPU, RAM, mkdir)
│       ├── progress.h / progress.c  # Progress bar
│       └── http_client.h / http_client.c  # HTTP download (curl)
├── docs/
│   └── ARCHITECTURE.md              # This file
├── Makefile                         # Cross-platform build system
├── README.md
├── LICENSE                          # MIT
└── .github/workflows/ci.yml        # GitHub Actions CI
```

**File count**: 36 source files (21 `.c` + 15 `.h`), all compile and link successfully.

---

## 14. Build System

### 14.1 Makefile Targets

```makefile
make              # Build olala binary (release, auto-detect platform)
make debug        # Build with debug symbols + sanitizers
make metal        # Build with Metal GPU (macOS ARM)
make cuda         # Build with CUDA GPU (Linux/Windows)
make test         # Run unit tests
make clean        # Clean build artifacts
make clean-all    # Clean + remove llama.cpp build
make install      # Install to /usr/local/bin
```

### 14.2 Build Process

1. Auto-detect platform (macOS/Linux/Windows) via `uname`
2. Auto-detect `cmake` (including Homebrew path)
3. Build llama.cpp → 9 static libraries (`libllama.a`, `libggml*.a`, etc.)
4. Compile 21 olala C source files
5. Link all → single `build/olala` binary

### 14.3 Compiler Flags

```
CC       = cc
CFLAGS   = -std=c17 -Wall -Wextra -Wpedantic -O3 -DNDEBUG
INCLUDES = -Iinclude -Isrc -Illama.cpp/include -Illama.cpp/ggml/include
LDFLAGS  = -framework Foundation -framework Accelerate
           -framework Metal -framework MetalKit -lc++
```

### 14.4 Current Build Output

```
Binary:   build/olala — 4.4 MB Mach-O arm64
Platform: macOS ARM64 (Apple Silicon)
GPU:      Metal (via libggml-metal.a)
Warnings: 2 minor (unused variables)
```

---

## 15. Development Phases

| Phase | Scope | Status |
|-------|-------|--------|
| **Phase 1: Foundation** | Project skeleton, Makefile, CLI, Backend, Model Manager, Logger, Config | ✅ Complete |
| **Phase 2: API Server + Downloads** | HTTP server, OpenAI API, SSE streaming, `olala pull`, `olala serve` | ✅ Complete |
| **Phase 3: Embedding + RAG** | Embedding API, vector store (HNSW), document chunking, RAG pipeline | 🔜 Next |
| **Phase 4: Multi-Model + LoRA** | Concurrent models, memory scheduling, LoRA hot-swap | 📋 Planned |
| **Phase 5: Function Calling + Vision** | Grammar-constrained generation, tool execution, LLaVA support | 📋 Planned |
| **Phase 6: Marketplace + Polish** | Custom catalog, auto-update, benchmarks, documentation | 📋 Planned |

---

## Dependencies

| Dependency | Usage | Bundled? |
|-----------|-------|----------|
| llama.cpp | Inference backend | ✅ Git submodule |
| ggml | Tensor operations | ✅ Part of llama.cpp |
| SQLite | Model registry DB | ✅ Amalgamation (Phase 3) |
| *(no other deps)* | — | — |

> **Zero external runtime dependencies.** HTTP server, JSON parser, HTTP client — all written from scratch in C.
