# Olala — Local LLM Platform

<p align="center">
  <strong>Run Large Language Models locally with maximum performance</strong>
</p>

<p align="center">
  <a href="#features">Features</a> •
  <a href="#quick-start">Quick Start</a> •
  <a href="#usage">Usage</a> •
  <a href="#api">API</a> •
  <a href="#building">Building</a>
</p>

---

## Features

- **Pure C/C++** — Zero runtime dependencies, single binary
- **GGUF Format** — Optimized for quantized models
- **OpenAI-Compatible API** — Drop-in replacement for local development
- **Multi-Model Serving** — Run multiple models simultaneously
- **GPU Acceleration** — CUDA (NVIDIA), Metal (Apple), ROCm (AMD)
- **RAG Pipeline** — Built-in embedding + vector search + retrieval
- **Function Calling** — Tool use with grammar-constrained generation
- **Vision Models** — Multimodal support (LLaVA-style)
- **LoRA Adapters** — Hot-swap adapters at runtime
- **Cross-Platform** — macOS, Linux, Windows

## Quick Start

```bash
# Clone
git clone --recursive https://github.com/ngaothien/olala.git
cd olala

# Build (macOS with Metal)
make metal

# Build (Linux/Windows)
make

# Run a model
./build/olala run path/to/model.gguf

# Start API server
./build/olala serve --port 11434
```

## Usage

### Interactive Chat
```bash
olala run llama3-8b.gguf --ctx 4096 --gpu -1 --verbose
```

### API Server
```bash
olala serve --port 11434 --models llama3

# Use with curl
curl http://localhost:11434/v1/chat/completions \
  -H 'Content-Type: application/json' \
  -d '{"model":"llama3","messages":[{"role":"user","content":"Hello!"}]}'
```

### Model Management
```bash
olala pull meta-llama/Llama-3-8B-GGUF    # Download from HuggingFace
olala list                                 # List models
olala info llama3                          # Model details
olala rm llama3                            # Remove model
```

## Building

### Requirements
- C/C++ compiler (gcc, clang, or MSVC)
- make
- Git (for submodules)

### Build Targets
```bash
make              # Release build
make debug        # Debug build
make metal        # macOS Metal GPU
make cuda         # NVIDIA CUDA GPU
make test         # Run tests
make install      # Install to /usr/local/bin
make clean        # Clean build
```

## API

OpenAI-compatible endpoints at `http://localhost:11434`:

| Endpoint | Description |
|----------|-------------|
| `POST /v1/chat/completions` | Chat completion (streaming SSE) |
| `POST /v1/completions` | Text completion |
| `POST /v1/embeddings` | Generate embeddings |
| `GET /v1/models` | List loaded models |
| `POST /v1/models/load` | Load a model |
| `POST /v1/rag/ingest` | Ingest documents for RAG |
| `POST /v1/rag/query` | RAG-augmented query |

## Architecture

Olala uses a layered architecture with a pluggable backend:

```
┌─────────────────────────────────┐
│  CLI / HTTP API Server          │ ← Interface Layer
├─────────────────────────────────┤
│  Chat · Embed · RAG · Tools    │ ← Application Layer
├─────────────────────────────────┤
│  Model Manager · Thread Pool   │ ← Core Layer
├─────────────────────────────────┤
│  Backend Interface (pluggable) │ ← Backend Layer
│  └── llama.cpp (default)       │
├─────────────────────────────────┤
│  CPU · CUDA · Metal · ROCm     │ ← Hardware Layer
└─────────────────────────────────┘
```

## License

MIT License — see [LICENSE](LICENSE) for details.
