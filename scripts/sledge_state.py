# SPDX-License-Identifier: GPL-3.0-or-later
"""Read and edit a Sledge VST3 state as a host (pedalboard's raw_state) holds it.

Layers: JUCE binary XML ('VC2!' + uint32 size + xml + NUL) around <VST3PluginState>, whose
<IComponent> is a juce::MemoryBlock base64 string ('<size>.<6-bit groups, LSB first>')
holding the processor's own binary XML (<Parameters ...>, then JUCE's private data).
"""

import re
import struct

TABLE = ".ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+"
_COMPONENT = re.compile(r"<IComponent>([^<]*)</IComponent>")


def juce_b64_decode(s):
    dot = s.index(".")
    size = int(s[:dot])
    bits = nbits = 0
    out = bytearray()
    for c in s[dot + 1:]:
        bits |= TABLE.index(c) << nbits
        nbits += 6
        while nbits >= 8:
            out.append(bits & 0xFF)
            bits >>= 8
            nbits -= 8
    if nbits and len(out) < size:
        out.append(bits & 0xFF)
    return bytes(out[:size])


def juce_b64_encode(data):
    nchars = (len(data) * 8 + 5) // 6
    value = int.from_bytes(data, "little")
    return f"{len(data)}." + "".join(TABLE[(value >> (6 * i)) & 63] for i in range(nchars))


def binary_xml_decode(b):
    if b[:4] != b"VC2!":
        raise ValueError("not a JUCE binary XML block")
    n = struct.unpack("<I", b[4:8])[0]
    return b[8:8 + n].split(b"\0")[0].decode("utf-8")


def binary_xml_encode(xml):
    body = xml.encode("utf-8") + b"\0"
    return b"VC2!" + struct.pack("<I", len(body)) + body


def inner_xml(state):
    """The processor's <Parameters> XML inside a host state."""
    m = _COMPONENT.search(binary_xml_decode(state))
    return binary_xml_decode(juce_b64_decode(m.group(1).strip()))


def without_profile(state):
    """The same state with no NAM profile in it, as a session saved without one.

    Restoring it clears a profile the instance recalled at its first prepare (Settings >
    Recall Profile), which a host that prepares before restoring would otherwise keep
    playing in place of the clip type."""
    outer = binary_xml_decode(state)
    m = _COMPONENT.search(outer)
    inner = binary_xml_decode(juce_b64_decode(m.group(1).strip()))
    inner = re.sub(r'\s(namProfilePath|namProfileFingerprint|namProfileEnabled)="[^"]*"', "", inner)
    encoded = juce_b64_encode(binary_xml_encode(inner))
    return binary_xml_encode(outer[:m.start(1)] + encoded + outer[m.end(1):])


if __name__ == "__main__":
    import os
    blob = os.urandom(1001)
    assert juce_b64_decode(juce_b64_encode(blob)) == blob
    assert binary_xml_decode(binary_xml_encode("<a x=\"1\"/>")) == "<a x=\"1\"/>"
    print("sledge_state: round trips ok")
