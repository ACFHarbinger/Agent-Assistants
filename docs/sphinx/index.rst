Agent-Assistants — knowledge-archive Python
===========================================

This Sphinx reference will be generated from the Python workers that replace
Second-Mind's ``middleware/src/second_mind/`` package (CAS and AI export).

.. note::

   **Native port.** The Qt dashboard and stdlib control service are the app.
   CAS/SymPy and GNN export run in ``control/src/agents/workers/`` once that
   lane lands them. See ``docs/moon/roadmaps/second_mind_merge.md`` (MW-CAS,
   MW-AI, MW-API) and ``docs/api/sphinx.md``.

   Until those packages exist, ``sphinx-build`` has nothing to document.
   That is expected; do not point autoapi at a deleted Tauri tree.

   Build locally::

      sphinx-build -b html docs/sphinx site/sphinx-api

.. toctree::
   :maxdepth: 3
   :caption: Python API Reference

   autoapi/index
