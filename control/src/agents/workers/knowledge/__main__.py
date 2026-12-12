"""``python -m src.agents.workers.knowledge``."""

from src.agents.workers.knowledge import HANDLERS
from src.agents.workers.protocol import serve

serve(HANDLERS)
