# GEMOS – Virtual Memory Management

## Overview
This project focuses on implementing virtual memory management mechanisms in GEMOS, an educational operating system. It explores how operating systems manage virtual address spaces, page tables, memory allocation, and process memory protection.

## Implemented Features

- **Memory Mapping (`mmap`)** – Implemented virtual memory area allocation and mapping using Virtual Memory Areas (VMAs).
- **Memory Unmapping (`munmap`)** – Implemented removal of mapped memory regions and associated resource management.
- **Memory Protection (`mprotect`)** – Implemented modification of memory access permissions.
- **Page Table Management** – Implemented multi-level page table operations and virtual-to-physical address translation.
- **Page Fault Handling** – Implemented handling of page faults during memory access.
- **Copy-on-Write (`cfork`)** – Implemented shared memory pages between parent and child processes, with copying triggered when a write fault occurs.

## Technologies Used

- C
- GEMOS Operating System
- Virtual Memory Management
- Multi-Level Page Tables
- Copy-on-Write

## Repository Structure

```text
GEMOS-Virtual-Memory/
├── v2p.c
└── README.md
```

## Learning Outcomes

- Understanding virtual and physical address translation.
- Working with multi-level page tables and page faults.
- Understanding memory allocation and protection mechanisms.
- Exploring process creation and Copy-on-Write memory management.

## Note
This is an academic operating systems project based on GEMOS, developed as part of coursework.
