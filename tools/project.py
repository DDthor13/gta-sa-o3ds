#!/usr/bin/env python3
"""The canonical projects, read without MSBuild (#4817: the user's decision of 2026-12-03, "projects as the source").

usage: project.py [--configuration Matching] [--platform Win32] [--units]

ide/vs2025/'s .vcxproj files are what's compiled and how: every unit and its project, each project's compiler
(MatchingToolchain: vc7 for cl 13, vc6 for VC6 SP5), the flags (AdditionalOptions, PreprocessorDefinitions,
AdditionalIncludeDirectories), the precompiled header each unit makes or uses (PrecompiledHeader,
PrecompiledHeaderFile, ForcedIncludeFiles) and what's left out of a configuration (ExcludedFromBuild), as Visual Studio
keeps them: the project's ItemDefinitionGroup for a configuration and an item's own metadata over it. Visual Studio
2022 and 2026 open and edit them; build.py, libsource.py and gen-ide.py read them here, on Windows and elsewhere alike,
with Python's own XML parser.

Only what the files have is evaluated: conditions of the forms '$(Configuration)|$(Platform)'=='A|B',
'$(Configuration)'=='A' and '$(Platform)'=='A' (and !=), $(MSBuildProjectDirectory) and $(MSBuildThisFileDirectory),
and %(Name) of an item's inherited metadata. Anything else stops with a message naming the file, rather than being
guessed at. Run alone it prints the units of a configuration with their settings (--units: their paths only).
"""
import collections
import os
import re
import sys
import xml.etree.ElementTree as ElementTree

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FOLDER = os.path.join(ROOT, "ide", "vs2025")
# the projects of the game and its libraries, in the order their units are listed
NAMES = ["gtasa", "renderware", "rwmbr", "rq_gles2", "rq_vulkan", "zlib", "libpng", "libjpeg", "libogg", "libvorbis"]
NAMESPACE = "{http://schemas.microsoft.com/developer/msbuild/2003}"
MATCHING = ("Matching", "Win32")
# the item types that are compiled: cl's, ML's and RC's
COMPILED = ("ClCompile", "MASM", "ResourceCompile")
CONDITION = re.compile(r"^\s*'([^']*)'\s*(==|!=)\s*'([^']*)'\s*$")
PROPERTY = re.compile(r"\$\(([A-Za-z_][A-Za-z0-9_]*)\)")
METADATA = re.compile(r"%\(([A-Za-z_][A-Za-z0-9_]*)\)")
# the metadata that is a list (Visual Studio's ;-separated), whose %(Name) is the inherited list
TOOLCHAINS = ("vc7", "vc6")

Unit = collections.namedtuple("Unit", "project kind path settings")


class ProjectError(SystemExit):
    pass


class Project:
    """One .vcxproj, evaluated for a configuration and platform: its properties, its item definitions by item type and
    its items, in the file's order."""

    def __init__(self, path, configuration, platform):
        self.path = path
        self.name = os.path.splitext(os.path.basename(path))[0]
        self.configuration, self.platform = configuration, platform
        self.folder = os.path.dirname(os.path.abspath(path))
        self.properties = {"Configuration": configuration, "Platform": platform,
                           "MSBuildProjectDirectory": self.folder, "MSBuildThisFileDirectory": self.folder + os.sep,
                           "MSBuildProjectName": self.name}
        self.definitions = collections.defaultdict(dict)
        self.items = []
        try:
            tree = ElementTree.parse(path)
        except ElementTree.ParseError as error:
            raise ProjectError(f"{self.relative()}: {error}")
        for element in tree.getroot():
            if not self.applies(element):
                continue
            tag = local(element.tag)
            if tag == "PropertyGroup":
                for prop in element:
                    if isinstance(prop.tag, str) and self.applies(prop):
                        self.properties[local(prop.tag)] = self.expand(prop.text or "", self.properties.get(local(prop.tag), ""))
            elif tag == "ItemDefinitionGroup":
                for definition in element:
                    if not isinstance(definition.tag, str) or not self.applies(definition):
                        continue
                    kind = self.definitions[local(definition.tag)]
                    for meta in definition:
                        if isinstance(meta.tag, str) and self.applies(meta):
                            name = local(meta.tag)
                            kind[name] = self.expand(meta.text or "", kind.get(name, ""), name)
            elif tag == "ItemGroup":
                for item in element:
                    if not isinstance(item.tag, str) or not self.applies(item) or "Include" not in item.attrib:
                        continue
                    kind = local(item.tag)
                    settings = dict(self.definitions.get(kind, {}))
                    for meta in item:
                        if isinstance(meta.tag, str) and self.applies(meta):
                            name = local(meta.tag)
                            settings[name] = self.expand(meta.text or "", settings.get(name, ""), name)
                    for include in item.attrib["Include"].split(";"):
                        if include.strip():
                            self.items.append(Unit(self.name, kind, self.repository_path(include.strip()), settings))

    def relative(self):
        return os.path.relpath(self.path, ROOT).replace(os.sep, "/")

    def applies(self, element):
        """Whether an element's Condition holds (one with none does)."""
        condition = element.attrib.get("Condition")
        if condition is None:
            return True
        match = CONDITION.match(condition)
        if not match:
            raise ProjectError(f"{self.relative()}: can't evaluate the condition {condition!r} (project.py reads "
                               "'$(Configuration)|$(Platform)'=='A|B', '$(Configuration)'=='A' and '$(Platform)'=='A')")
        left, operator, right = match.groups()
        if PROPERTY.sub("", left).replace("|", "").strip():
            raise ProjectError(f"{self.relative()}: can't evaluate the condition {condition!r}")
        for name in PROPERTY.findall(left):
            if name not in ("Configuration", "Platform"):
                raise ProjectError(f"{self.relative()}: the condition {condition!r} reads $({name}), which project.py "
                                   "doesn't evaluate")
        value = PROPERTY.sub(lambda m: self.properties[m[1]], left)
        return (value.lower() == right.lower()) == (operator == "==")

    def expand(self, text, inherited, name=None):
        """A value with $(Property) of the known ones and %(name) of what's inherited put in."""
        text = text.strip()

        def metadata(match):
            if match[1] != name:
                raise ProjectError(f"{self.relative()}: %({match[1]}) in {name or 'a property'} isn't read by project.py "
                                   "(only a metadata's own inherited value is)")
            return inherited

        text = METADATA.sub(metadata, text)

        def prop(match):
            if match[1] in self.properties:
                return self.properties[match[1]]
            # a property of Visual Studio's own (VCTargetsPath, IncludePath...), left as it is: the Matching values
            # project.py reads have none of them
            return match[0]

        return PROPERTY.sub(prop, text)

    def repository_path(self, include):
        """An item's path from the root, with /, as build.py names sources (src/Game/win/event.cpp)."""
        path = self.expand(include, "")
        path = os.path.normpath(os.path.join(self.folder, path.replace("\\", os.sep)))
        return os.path.relpath(path, ROOT).replace(os.sep, "/")

    def toolchain(self):
        value = self.properties.get("MatchingToolchain", "")
        if value not in TOOLCHAINS:
            raise ProjectError(f"{self.relative()}: MatchingToolchain is {value!r}, not one of {', '.join(TOOLCHAINS)}")
        return value


def local(tag):
    return tag[len(NAMESPACE):] if tag.startswith(NAMESPACE) else tag


def split_list(value):
    """A ;-separated metadata as its parts, empty ones and Visual Studio's unexpanded %(...) left out."""
    return [part.strip() for part in value.split(";") if part.strip() and not part.strip().startswith("%(")]


_cache = {}


def projects(configuration=MATCHING[0], platform=MATCHING[1]):
    """The canonical projects evaluated for a configuration, by name, those of NAMES that are there."""
    key = (configuration, platform)
    if key not in _cache:
        found = collections.OrderedDict()
        for name in NAMES:
            path = os.path.join(FOLDER, name + ".vcxproj")
            if os.path.exists(path):
                found[name] = Project(path, configuration, platform)
        _cache[key] = found
    return _cache[key]


def excluded(settings):
    return settings.get("ExcludedFromBuild", "").strip().lower() == "true"


def units(configuration=MATCHING[0], platform=MATCHING[1], kinds=COMPILED):
    """The compiled items of every project in a configuration, ExcludedFromBuild ones left out, in project order. In
    Matching, a project with no MatchingToolchain has none (libogg and libvorbis are Normal's only)."""
    return [unit for project in projects(configuration, platform).values() for unit in project.items
            if unit.kind in kinds and not excluded(unit.settings)
            and ((configuration, platform) != MATCHING or "MatchingToolchain" in project.properties)]


def items(configuration=MATCHING[0], platform=MATCHING[1]):
    """Every item of every project (headers, excluded files and all), in project order."""
    return [unit for project in projects(configuration, platform).values() for unit in project.items]


def main():
    configuration = sys.argv[sys.argv.index("--configuration") + 1] if "--configuration" in sys.argv else MATCHING[0]
    platform = sys.argv[sys.argv.index("--platform") + 1] if "--platform" in sys.argv else MATCHING[1]
    for unit in units(configuration, platform):
        if "--units" in sys.argv:
            print(unit.path)
            continue
        shown = {k: v for k, v in unit.settings.items() if k in ("AdditionalOptions", "PrecompiledHeader",
                                                                   "PrecompiledHeaderFile", "ForcedIncludeFiles",
                                                                   "PreprocessorDefinitions")}
        print(f"{unit.project:10} {unit.kind:15} {unit.path} {shown}")


if __name__ == "__main__":
    main()
