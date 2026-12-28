# CAR (Calynda ARchive)

## Overview

The CAR module implements the Calynda ARchive format for packaging source code. A CAR file bundles the `.cal` source files of a directory tree into a single binary archive. The archive holds source text, not compiled code.

## Purpose

- Package the source files of a multi-file program into one file that `calynda build`, `run`, `asm` and `check` accept in place of a `.cal` file
- Distribute a library as one file that other programs import with `--archive`
- List the symbols a package in an archive exports, so the compiler can resolve imports against it

## Key Components

### Files

- **car.c/h**: CAR archive API and data structures
- **car_read.c**: Reading and parsing CAR archives, and collecting a package's exported symbols
- **car_write.c**: Writing and serializing CAR archives
- **car_dir.c**: Directory tree scanning for archive creation

The command-line side (`calynda pack`, and compiling a `.car`) is in `../cli/car/`.

## Binary Format

### File Structure
```
Magic:        "CAR\x01" (4 bytes)
File Count:   uint32_le (4 bytes)

For each file:
    Path Length:    uint32_le
    Path:           UTF-8 string (relative path)
    Content Length: uint32_le
    Content:        UTF-8 source code
```

### Example
```
43 41 52 01              # Magic: "CAR", version 1
02 00 00 00              # File count: 2

0C 00 00 00              # Path length: 12
73 72 63 2F 6D 61 69 6E  # Path: "src/main.cal"
2E 63 61 6C
12 00 00 00              # Content length: 18
...                      # Content (18 bytes)

0D 00 00 00              # Path length: 13
73 72 63 2F 75 74 69 6C  # Path: "src/utils.cal"
73 2E 63 61 6C
2A 00 00 00              # Content length: 42
...                      # Content (42 bytes)
```

## Data Structures

### CAR Archive
```c
typedef struct {
    CarFile *files;
    size_t   file_count;
    size_t   file_capacity;
    char     error_message[256];
    bool     has_error;
} CarArchive;
```

### CAR File
```c
typedef struct {
    char   *path;            // Relative path (e.g., "src/main.cal")
    char   *content;         // Source code content
    size_t  content_length;  // Length in bytes
} CarFile;
```

## Usage

### Creating a CAR Archive from Directory
```c
CarArchive archive;
car_archive_init(&archive);

// Add all .cal files from directory
if (!car_archive_add_directory(&archive, "./src")) {
    fprintf(stderr, "Error: %s\n", car_archive_get_error(&archive));
    return 1;
}

// Write to file
if (!car_archive_write(&archive, "mylib.car")) {
    fprintf(stderr, "Error: %s\n", car_archive_get_error(&archive));
    return 1;
}

car_archive_free(&archive);
```

### Reading a CAR Archive
```c
CarArchive archive;
car_archive_init(&archive);

if (!car_archive_read(&archive, "mylib.car")) {
    fprintf(stderr, "Error: %s\n", car_archive_get_error(&archive));
    return 1;
}

// Find specific file
const CarFile *file = car_archive_find_file(&archive, "src/main.cal");
if (file) {
    printf("Content:\n%.*s\n", (int)file->content_length, file->content);
}

car_archive_free(&archive);
```

### Adding Files Programmatically
```c
CarArchive archive;
car_archive_init(&archive);

const char *source = "package com.example;\n// ...";
car_archive_add_file(&archive, "com/example/main.cal", source, strlen(source));

car_archive_write(&archive, "output.car");
car_archive_free(&archive);
```

## Directory Scanning

The `car_dir.c` module recursively scans a directory:
- It adds every regular file whose name ends in `.cal`, including files in hidden directories.
- It stores each file under its path relative to the scanned directory, with forward slashes.
- It follows symbolic links and does not detect cycles.

## Use Cases

### Multi-File Programs
Pack a directory and compile the archive. The files in the archive are compiled together as one program, so a top-level binding in one file is visible in the others without an import:
```bash
calynda pack ./project -o project.car
calynda run project.car
```

`-o` is optional; without it the archive is written to `project.car` in the current directory.

A file in the archive may still import another file of the same archive, provided the import names that file's path inside the archive: `import app.util.math;` matches `app/util/math.cal`. Such imports are removed when the files are merged. An import of a package whose path is not in the archive is treated like any other import.

### Library Distribution
Package a library as a CAR file and pass it to the compiler as a dependency:
```bash
calynda pack ./lib -o utils.car
calynda build --archive utils.car main.cal -o main
```

`--archive` may be repeated, and `--archive-path dir` adds every `.car` file in a directory.

### Importing from a Dependency Archive
A library file declares its package and exports its bindings:
```cal
package com.example.utils;

export int32 twice = (int32 x) -> x * 2;
```

The program imports the exported names selectively or with a wildcard:
```cal
import io.stdlib;
import com.example.utils.{twice};

start(string[] args) -> {
    stdlib.print(`${twice(21)}`);
    return 0;
};
```

An import that names neither `io.stdlib`, nor a package from an `--archive` dependency, nor a file of the archive being compiled, is an error.

## Error Handling

CAR operations record an error message in the archive (`car_archive_get_error`) for:
- An invalid magic or unsupported version
- A truncated archive
- I/O errors
- Memory allocation failures

## Design Notes

- The format has no compression, checksums or metadata.
- All strings are UTF-8 encoded.
- Paths use forward slashes.
- The fourth magic byte is the format version (currently 1).
- Archives can be read from memory (`car_archive_read_from_memory`) without unpacking to disk.
