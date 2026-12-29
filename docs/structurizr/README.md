# Structurizr C4 Model

Render locally with Structurizr Lite:

```bash
docker run -it --rm -p 8080:8080 \
  -v $(pwd)/docs/structurizr:/usr/local/structurizr \
  structurizr/lite
open http://localhost:8080
```

Export to Mermaid/PlantUML via the Structurizr CLI:

```bash
structurizr-cli export -workspace docs/structurizr/workspace.dsl \
  -format mermaid -output docs/structurizr/diagrams/
```

Edit [`workspace.dsl`](workspace.dsl) to update the model. It is the single source of truth for the Context/Container/Component diagrams of the current stack: the Qt dashboard, Python control, TUI, and Android companion. [`../ARCHITECTURE.md`](../ARCHITECTURE.md) is the historical Tauri page. Current architecture is in [ADR 0004](../adr/0004-cpp-python-port.md) and [DEVELOPMENT.md](../DEVELOPMENT.md).
