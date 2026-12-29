"""Readers turn a user's own files into a generic Scene. Add a module with NAME, list_rooms, load_room."""
from . import obj, sh2pc

READERS = {m.NAME: m for m in (obj, sh2pc)}
