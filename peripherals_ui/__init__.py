"""Modular virtual peripheral widgets and simulator bridges."""

from .display_40x24 import CompositeDisplay40x24
from .keyboard_ascii import AsciiKeyboardModule
from .audio_speaker import AudioSpeakerModule
from .renode_cpu_bridge import RenodeCpuBridge
from .serial_console import SerialConsoleModule
from .parallel_port_monitor import ParallelPortMonitorModule
from .apple2_video import Apple2VideoModule
from .c64_video import C64VideoModule
from .c64_sid_audio import SidAudioModule
from .c64_sid_inspector import C64SidInspectorModule
from .keyboard_c64 import C64KeyboardModule
from .c64_gpio_panel import C64GpioPanelModule
from .c64_storage_panel import C64StoragePanelModule

__all__ = [
    "CompositeDisplay40x24",
    "AsciiKeyboardModule",
    "AudioSpeakerModule",
    "RenodeCpuBridge",
    "SerialConsoleModule",
    "ParallelPortMonitorModule",
    "Apple2VideoModule",
    "C64VideoModule",
    "SidAudioModule",
    "C64SidInspectorModule",
    "C64KeyboardModule",
    "C64GpioPanelModule",
    "C64StoragePanelModule",
]
