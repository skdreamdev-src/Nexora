# Gameplay Flow (Mermaid)

```mermaid
flowchart TD
    A[Launch game] --> B[Settings and permissions]
    B --> C[Calibration]
    C --> D[Enter gym and training session]
    D --> E[Tracking detects action]
    E --> F[Combat logic and opponent reaction]
    D --> G[Player speaks]
    G --> H[Transcription and dialogue routing]
    H --> I[Persona and game context]
    I --> J[Opponent response and voice]
    F --> K[Score and session state]
    J --> K
    K --> L[Round or session end]
    L --> M[Results and replay]
```
