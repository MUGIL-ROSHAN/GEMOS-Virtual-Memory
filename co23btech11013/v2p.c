#include <types.h>
#include <mmap.h>
#include <fork.h>
#include <v2p.h>
#include <page.h>

// definition for boolean operations (for ease of understanding the code).
#ifndef BOOL__
    #define BOOL__
    #define bool int
    #define true 1
    #define false 0
#endif

// Degugging macors
#define FORMAT_(type) FORMAT_##type
#define FORMAT_string "%s"
#define FORMAT_int "%d"
#define FORMAT_hex "%x"
#define NODE_UNIT 4096 // Least Node Size
#define PRINT(val,type) printk("value of %s @ line %d in function %s :" FORMAT_(type) "\n",#val,__LINE__,__func__,val) // To print the value of a expression with the line and function name.

// the below functions are made so the stats variable doesn't have multiple instanceses.
// function to initialize the vm_area structure
void Init_VMA(struct vm_area *vma,u64 start_addr,u64 end_addr,int flags){
    vma->vm_start = start_addr;
    vma->vm_end = end_addr;
    vma->access_flags = flags;
    vma->vm_next = NULL;
    stats->num_vm_area++;
}

// function to free the vm_area structure
void Del_VMA(struct vm_area * vma){
    os_free(vma,sizeof(vma));
    stats->num_vm_area--;
}

// helper function for {mmap,munmap,...}.
void Page_val(u64 addr, u64 _Page[5]);
u64 Traverse_VMA(struct vm_area * VMA_head,u64 addr, int length, u32 access_flag);
u64 Combine_VMA(struct vm_area * prev, u64 addr, int length, u32 access_flag);
struct vm_area * Traverse_DelVMA(struct vm_area * start_vma,u64 addr,int length);
struct vm_area * Traverse_ChnVMA(struct vm_area * start_vma,struct vm_area * prev_vma,u64 addr,int length,u32 access_flags);
u32 check_page(u64 * page_ptr, u64 index,u32 access_flags,bool set_read_only);
void Del_pfn(u64 addr, int length);
void Chn_pfn(u64 addr, int length,u32 access_flags);
void Form_PT(u64 addr, struct exec_context * ctx , struct exec_context * child_ctx);

// addr is given only for the last node case (i.e. vm_node->vm_next == NULL)
u64 Traverse_VMA(struct vm_area * VMA_head,u64 addr,int length, u32 access_flag){
    // pointer used to traverse the linked list
    struct vm_area * current = VMA_head;
    while (current != NULL){
        // case 1 : end node
        if (current->vm_next == NULL){
            if (((addr == 0) ? current->vm_end : addr) + (u64) length > MMAP_AREA_END) return -EINVAL;
            // combining...
            else return Combine_VMA(current, ((addr == 0) ? current->vm_end : addr), length, access_flag);
        }
        // case 2 : middle node
        else if (current->vm_end + length <= current->vm_next->vm_start){
            // combining...
            return Combine_VMA(current, current->vm_end, length, access_flag);
        }
        // iterate to the next node
        current = current->vm_next;
    }
    
}

u64 Combine_VMA(struct vm_area * prev, u64 addr, int length, u32 access_flag){
    // check if the merging is possible with the before node
    bool compatable_prev = (addr == prev->vm_end && access_flag == prev->access_flags);
    // check if the merging is possible with the next node (the false is default just in case if the current node is the last node).
    bool compatable_next = false;
    if (prev->vm_next != NULL){
        bool compatable_next = (addr + length == prev->vm_next->vm_start && access_flag == prev->vm_next->access_flags); 
    }
    //can only be combined with previous vma
    if(compatable_prev && !compatable_next)
    {
        prev->vm_end+=length;
    }
    //can only be combined with next vma
    else if (compatable_next && !compatable_prev)
    {
        prev->vm_next->vm_start = addr;
    }
    //can be combined with both
    else if(compatable_prev && compatable_next)
    {
        struct vm_area *rem_vma = prev->vm_next;
        prev->vm_end = rem_vma->vm_end;
        prev->vm_next = rem_vma->vm_next;
        Del_VMA(rem_vma);
    }
    // can not be combined with any
    else{
        struct vm_area *new_vma = os_alloc(sizeof(struct vm_area));
        Init_VMA(new_vma, addr, addr + length, access_flag);
        new_vma->vm_next = prev->vm_next;
        prev->vm_next = new_vma;
    }
    return addr;
}

struct vm_area * Traverse_DelVMA(struct vm_area * start_vma,u64 addr,int length){
    // the end address for the deletion region.
    u64 end_addr = addr + length;

    // remove if the node is inside the deletion region.
    while (start_vma != NULL){
        if (end_addr >= start_vma->vm_end) {   
            struct vm_area * hold_vma = start_vma;
            start_vma = start_vma->vm_next;
            if (hold_vma->vm_start >= addr){
                Del_VMA(hold_vma);
            }
        }
        else{
            break;
        }
    }
    // return the last node near the deletion region.
    return start_vma;
}

struct vm_area * Traverse_ChnVMA(struct vm_area * start_vma,struct vm_area * startprev_vma,u64 addr,int length,u32 access_flags){
    // the end address for the change_mode region.
    u64 end_addr = addr + length;
    struct vm_area * prev_vma = startprev_vma;

    // change the access flags for the nodes in the change_mode region.
    while (start_vma != NULL){
        if (end_addr >= start_vma->vm_end){
            if (start_vma->vm_start >= addr){
                start_vma->access_flags = access_flags;
            }
            prev_vma = start_vma;
            start_vma = start_vma->vm_next;
        }
        else break;
    }

    // return the last node near the change_mode region.
    return prev_vma;
}
// returns the offset for the page table for each level.
void Page_val(u64 addr, u64 _Page[5]){
    _Page[0] = (addr >> 0x27); //pgd_t index
    _Page[1] = (addr >> 0x1E) & 0x1FF; //pud_t index
    _Page[2] = (addr >> 0x15) & 0x1FF; //pmd_t index
    _Page[3] = (addr >> 0xC) & 0x1FF; //pte_t index
    _Page[4] = (addr & 0xFFF); //offset 
}
// checks if the page is present or not and allocates a new page if not present.
u32 check_page(u64 * page_ptr, u64 index,u32 access_flags,bool user){
    if (page_ptr == NULL) return -EINVAL;

    //check present bit
    if ((page_ptr[index] & 1) == 0){
        u64 pfn = os_pfn_alloc(((user) ? USER_REG : OS_PT_REG));
        
        if (pfn == 0) return -EINVAL;
        
        page_ptr[index] = pfn << 0xC;
        page_ptr[index] |= 0x1;
        page_ptr[index] |= 0x10;
        // get_pfn(pfn);
        if (access_flags == PROT_READ|PROT_WRITE){
            page_ptr[index] |= 0x8;
        }
        else if (user){
            page_ptr[index] &= ~0x8;
        }
        return 1;
    }
    return 0;
}
// Delete the page frame number from the page table and free the page frame.
void Del_pfn(u64 addr, int length){
    struct exec_context * ctx = get_current_ctx();
    u64 Page[5];
    u64 * p_ptr = osmap(ctx->pgd);
    u64 end_addr = addr + length;
    while (addr <= end_addr){
        Page_val(addr, Page);
        for (int i = 0;i < 3;i++){
            if ((p_ptr[Page[i]] & 0x1) == 0) return;
            p_ptr = osmap(p_ptr[Page[i]] >> 0xC);
        }

        if ((p_ptr[Page[3]] & 0x1) == 0) return;

        u64 pfn = p_ptr[Page[3]] >> 0xC;
        p_ptr[Page[3]] = 0x0;
        
        if (get_pfn_refcount(pfn) == 0) return;
        put_pfn(pfn);
        if (get_pfn_refcount(pfn) == 0){
            os_pfn_free(USER_REG, pfn);
        }
        
        asm volatile("invlpg (%0);" ::"r"(addr) : "memory");
        addr += NODE_UNIT;
    }
}

void Chn_pfn(u64 addr, int length,u32 access_flags){
    struct exec_context * ctx = get_current_ctx();
    u64 Page[5];
    u64 * p_ptr = osmap(ctx->pgd);
    u64 end_addr = addr + length;
    while (addr < end_addr){
        Page_val(addr, Page);
        for (int i = 0;i < 3;i++){
            if ((p_ptr[Page[i]] & 0x1) == 0) return;
            p_ptr = osmap(p_ptr[Page[i]] >> 0xC);                               
        }

        if ((p_ptr[Page[3]] & 0x1) == 0) return;
        u64 pfn = p_ptr[Page[3]] >> 0xC;

        if (access_flags == (PROT_READ|PROT_WRITE)){
            if (get_pfn_refcount(pfn) > 1){
                u64 new_pfn = os_pfn_alloc(USER_REG);
                p_ptr[Page[3]] = new_pfn << 0xC;
                p_ptr[Page[3]] |= 0x1;
                p_ptr[Page[3]] |= 0x10;
                p_ptr[Page[3]] |= 0x8;
                
                put_pfn(pfn);
                if (get_pfn_refcount(pfn) == 0){
                    os_pfn_free(USER_REG, pfn);
                }
                
                p_ptr = osmap(ctx->pgd);
                for (int i = 0;i < 4;i++){
                    p_ptr[Page[i]] |= 0x8;
                    p_ptr = osmap(p_ptr[Page[i]] >> 0xC);
                }
            }
        }
        else if (access_flags == PROT_READ){
            p_ptr[Page[3]] &= ~0x8;
            
        }

        asm volatile("invlpg (%0);" ::"r"(addr) : "memory");
        addr += NODE_UNIT;
    }
}

void formhelp(u64 * p_ptr,u64 * c_ptr,u64 index){
    if ((p_ptr[index] & 0x1) != 0 && (c_ptr[index] & 0x1) == 0){
        u64 pfn = os_pfn_alloc(OS_PT_REG); // pud_t
        c_ptr[index] = (pfn << 0xC);
        c_ptr[index] |= 0x1;
        c_ptr[index] |= 0x10;
    }
}

void Form_PT(u64 addr, struct exec_context * ctx , struct exec_context * child_ctx){
    u64 Page[5];
    Page_val(addr, Page);
    // printk("------------------\n");
    // PRINT(addr,hex);
    // u64 * ptr = osmap(ctx->pgd);
    // for (int i = 0;i < 4;i++){
    //     PRINT(ptr[Page[i]],hex);
    //     ptr = osmap(ptr[Page[i]] >> 0xC);
    // }
    // printk("------------------\n");

    u64 * p_ptr = osmap(ctx->pgd); // pgd_t address pointer
    u64 * c_ptr = osmap(child_ctx->pgd);

    formhelp(p_ptr,c_ptr,Page[0]); 
    
    p_ptr = osmap(p_ptr[Page[0]] >> 0xC); // pud_t address pointer
    c_ptr = osmap(c_ptr[Page[0]] >> 0xC);
    
    formhelp(p_ptr,c_ptr,Page[1]);
    
    p_ptr = osmap(p_ptr[Page[1]] >> 0xC); // pmd_t address pointer
    c_ptr = osmap(c_ptr[Page[1]] >> 0xC);

    formhelp(p_ptr,c_ptr,Page[2]);

    p_ptr = osmap(p_ptr[Page[2]] >> 0xC); // pte_t address pointer
    c_ptr = osmap(c_ptr[Page[2]] >> 0xC);

    if ((p_ptr[Page[3]] & 0x1) == 0) return;
    if ((c_ptr[Page[3]] & 0x1) == 0){
        u64 pfn = p_ptr[Page[3]] >> 0xC;
        get_pfn(pfn);
        c_ptr[Page[3]] = ((pfn << 0xC) | 0x11);
        p_ptr[Page[3]] &= ~0x8;
        c_ptr[Page[3]] &= ~0x8;
    }

    asm volatile("invlpg (%0);" ::"r"(addr) : "memory");
}
/* 
 * You may define macros and other helper functions here
 * You must not declare and use any static/global variables 
 * */


/**
 * mprotect System call Implementation.
 */
long vm_area_mprotect(struct exec_context *current, u64 addr, int length, int prot)
{
    // basic checks
    // PRINT(addr,hex);
    if (length <= 0){
        return -EINVAL;
    }
    if (prot != 1 && prot != 3){
        return -EINVAL;
    }
    if (current->vm_area == NULL){
        return -EINVAL;
    }
    
    struct vm_area * curr_vma = current->vm_area->vm_next;
    struct vm_area * prev_vma = current->vm_area;
    int corrected_length = (length + NODE_UNIT - 1) & ~(NODE_UNIT - 1);
    
    Chn_pfn(addr, corrected_length, prot);
    while (curr_vma != NULL){
        if (addr >= curr_vma->vm_end && addr <= curr_vma->vm_next->vm_start){
            struct vm_area * endprev_vma = Traverse_ChnVMA(curr_vma->vm_next,curr_vma, addr, corrected_length,prot);
            struct vm_area * end_vma = endprev_vma->vm_next;
            u64 end_addr = addr + corrected_length;
            if (end_vma != NULL){
                if (end_vma->vm_start < end_addr && end_vma->access_flags != prot){
                    struct vm_area * new_vma = os_alloc(sizeof(struct vm_area));
                    Init_VMA(new_vma,end_vma->vm_start,end_addr,prot);
                    end_vma->vm_start = end_addr;

                    new_vma->vm_next = end_vma;
                    endprev_vma->vm_next = new_vma;
                }
            }
            return 0;
        }
        else if (addr >= curr_vma->vm_start && addr <= curr_vma->vm_end){
            struct vm_area * endprev_vma = Traverse_ChnVMA(curr_vma,prev_vma, addr, corrected_length,prot);
            struct vm_area * end_vma = endprev_vma->vm_next;
            u64 end_addr = addr + corrected_length;
            if (endprev_vma == curr_vma && (curr_vma->vm_end == end_addr && end_vma->vm_start == end_addr) && curr_vma->access_flags != prot && end_vma->access_flags == prot){
                curr_vma->vm_end = addr;
                end_vma->vm_start = addr;
            }
            else if (end_vma == curr_vma && curr_vma->vm_end > end_addr && curr_vma->access_flags != prot){
                // inbetween vma
                struct vm_area * new1_vma = os_alloc(sizeof(struct vm_area));
                // splitted vma
                struct vm_area * new2_vma = os_alloc(sizeof(struct vm_area));
                
                Init_VMA(new1_vma,addr,end_addr,prot);
                Init_VMA(new2_vma,end_addr,curr_vma->vm_end,curr_vma->access_flags);
                curr_vma->vm_end = addr;
                
                new2_vma->vm_next = curr_vma->vm_next;
                new1_vma->vm_next = new2_vma;
                curr_vma->vm_next = new1_vma;
            }
            else{
                if (curr_vma->access_flags != prot){
                    struct vm_area * new_vma = os_alloc(sizeof(struct vm_area));
                    Init_VMA(new_vma,addr,curr_vma->vm_end,prot);
                    curr_vma->vm_end = addr;

                    new_vma->vm_next = curr_vma->vm_next;
                    curr_vma->vm_next = new_vma;
                    
                    if (endprev_vma == curr_vma) endprev_vma = new_vma;
                }
                
                if (end_vma != NULL){
                    if (end_vma->vm_start < end_addr && end_vma->access_flags != prot){
                        struct vm_area * new_vma = os_alloc(sizeof(struct vm_area));
                        Init_VMA(new_vma,end_vma->vm_start,end_addr,prot);
                        new_vma->vm_next = end_vma;
                        endprev_vma->vm_next = new_vma;
                        end_vma->vm_start = end_addr;
                    }
                }
            }
            return 0;
        }
        prev_vma = curr_vma;
        curr_vma = curr_vma->vm_next;
    }

    return -EINVAL;
}

/**
 * mmap system call implementation.
 */
long vm_area_map(struct exec_context *current, u64 addr, int length, int prot, int flags)
{
    // basic checks
    if (length <= 0){
        return -EINVAL;
    }
    if (prot != 1 && prot != 3){
        return -EINVAL;
    }
    if (flags != MAP_FIXED && flags != 0){
        return -EINVAL;
    }
    
    // No dummy head
    if (current->vm_area == NULL){
        struct vm_area * new_vma = os_alloc(sizeof(struct vm_area));
        Init_VMA(new_vma, MMAP_AREA_START, MMAP_AREA_START + NODE_UNIT, 0x0);
        current->vm_area = new_vma;
    }
    
    struct vm_area * curr_vma = current->vm_area;
    int corrected_length = (length + NODE_UNIT - 1) & ~(NODE_UNIT - 1);
    // No hint for the address
    if (addr == 0){
        if (flags == MAP_FIXED){
            return -EINVAL;
        }
        return Traverse_VMA(curr_vma,0,corrected_length, prot);
    }
    else{
        while (curr_vma != NULL){
            // case 1 : addr is inside a VMA
            if (addr >= curr_vma->vm_start && addr <= curr_vma->vm_end){
                if (flags == MAP_FIXED) return -EINVAL;
                return Traverse_VMA(current->vm_area,0,corrected_length, prot);   
            }
            
            // case 2 : Inbetween two VMAs
            else if (addr >= curr_vma->vm_end && (curr_vma->vm_next != NULL && addr <= curr_vma->vm_next->vm_start)){
                if (addr + corrected_length > curr_vma->vm_next->vm_start){
                    if (flags == MAP_FIXED) return -EINVAL;
                    Traverse_VMA(current->vm_area,0, corrected_length, prot);
                }
                return Combine_VMA(curr_vma, addr, corrected_length, prot);
            }
            
            // case 3 : addr is after last VMA
            else if (addr >= curr_vma->vm_end && curr_vma->vm_next == NULL){
                // trying fit the VMA after the last VMA
                if (Traverse_VMA(curr_vma,addr,corrected_length, prot) == -EINVAL){
                    // Couldn't fit the VMA
                    if (flags == MAP_FIXED) return -EINVAL;
                    
                    // Try new
                    return Traverse_VMA(current->vm_area,0,corrected_length, prot);
                }
                else{
                    // Successfully fitted the VMA
                    return addr;
                }
            }

            curr_vma = curr_vma->vm_next;
        }
        return -EINVAL;
    }
}

/**
 * munmap system call implemenations
 */
long vm_area_unmap(struct exec_context *current, u64 addr, int length)
{
    // basic checks
    if (length <= 0){
        return -EINVAL;
    }
    if (addr == 0){
        return -EINVAL;
    }
    if (current->vm_area == NULL){
        return -EINVAL;
    }

    struct vm_area * curr_vma = current->vm_area;
    int corrected_length = (length + NODE_UNIT - 1) & ~(NODE_UNIT - 1);
    
    Del_pfn(addr, corrected_length);
    
    while (curr_vma != NULL){
        if (addr >= curr_vma->vm_end && addr <= curr_vma->vm_next->vm_start){
            struct vm_area * end_vma = Traverse_DelVMA(curr_vma->vm_next, addr, corrected_length);
            u64 end_addr = addr + corrected_length;
            curr_vma->vm_next = end_vma;
            if (end_vma != NULL){
                if (end_addr > end_vma->vm_start){
                    end_vma->vm_start = end_addr;
                }
            }
            return 0;
        }
        else if (addr >= curr_vma->vm_start && addr <= curr_vma->vm_end){
            struct vm_area * end_vma = Traverse_DelVMA(curr_vma, addr, corrected_length);
            u64 end_addr = addr + corrected_length;
            if (end_vma == curr_vma){
                struct vm_area * new_vma = os_alloc(sizeof(struct vm_area));
                Init_VMA(new_vma,end_addr,curr_vma->vm_end,curr_vma->access_flags);
                new_vma->vm_next = curr_vma->vm_next;
                curr_vma->vm_next = new_vma;
                curr_vma->vm_end = addr;
            }
            else {
                curr_vma->vm_end = addr;
                curr_vma->vm_next = end_vma;
                if (end_vma != NULL){
                    if (end_addr > end_vma->vm_start){
                        end_vma->vm_start = end_addr;
                    }
                }
            }
            return 0;
        }
        curr_vma = curr_vma->vm_next;
    }
    return -EINVAL;
}

/**
 * Function will invoked whenever there is page fault for an address in the vm area region
 * created using mmap
 */
// pte_entry_va = &p_ptr[Page[3]];


long vm_area_pagefault(struct exec_context *current, u64 addr, int error_code)
{
    if (addr < 0){
        return -EINVAL;
    }

    struct vm_area * curr_vma = current->vm_area;

    
    bool found = false;
    while (curr_vma != NULL){
        if (addr >= curr_vma->vm_start && addr < curr_vma->vm_end){
            found = true;
            break;
        }
        else if (addr < curr_vma->vm_start){
            break;
        }
        curr_vma = curr_vma->vm_next;
    }
    if (!found) return -EINVAL;
    
    if (error_code == 0x6 && curr_vma->access_flags == PROT_READ){
        return -EINVAL;
    }
    
    if (error_code == 0x7){
        
        if (curr_vma->access_flags == PROT_READ) return -EINVAL;
        // write access in read-only area
        else{
            return handle_cow_fault(current, addr, curr_vma->access_flags);
        }
    }
    
    u64 Page_index[5];
    Page_val(addr, Page_index);
    
    u64 * p_ptr = osmap(current->pgd); // pgd_t address pointer
    if (check_page(p_ptr,Page_index[0],curr_vma->access_flags, false) == -EINVAL) return -EINVAL;
    
    p_ptr = osmap(p_ptr[Page_index[0]] >> 0xC); // pud_t address pointer
    if (check_page(p_ptr,Page_index[1],curr_vma->access_flags, false) == -EINVAL) return -EINVAL;
    
    p_ptr = osmap(p_ptr[Page_index[1]] >> 0xC); // pmd_t address pointer
    if (check_page(p_ptr,Page_index[2],curr_vma->access_flags, false) == -EINVAL) return -EINVAL;
    
    p_ptr = osmap(p_ptr[Page_index[2]] >> 0xC); // pte_t address pointer
    int temp = check_page(p_ptr,Page_index[3],curr_vma->access_flags, true);
    if (temp == -EINVAL){
        return -EINVAL;
    }
    if (temp == 1){
        // https://forum.osdev.org/viewtopic.php?t=33519
        asm volatile("invlpg (%0);" ::"r"(addr) : "memory");
    }
    
    return 1;
}

/**
 * cfork system call implemenations
 * The parent returns the pid of child process. The return path of
 * the child process is handled separately through the calls at the 
 * end of this function (e.g., setup_child_context etc.)
 */

long do_cfork(){
    u32 pid;
    struct exec_context *new_ctx = get_new_ctx();
    struct exec_context *ctx = get_current_ctx();
     /* Do not modify above lines
     * 
     * */   
     /*--------------------- Your code [start]---------------*/
     // address space copy

     new_ctx->ppid = ctx->pid;
     new_ctx->type = ctx->type;
     new_ctx->state = READY;
     new_ctx->used_mem = ctx->used_mem;
     new_ctx->regs = ctx->regs;

     for (int i = 0;i < MAX_MM_SEGS;i++) new_ctx->mms[i] = ctx->mms[i];
     for (int i = 0;i < MAX_OPEN_FILES;i++) new_ctx->files[i] = ctx->files[i];

     if (ctx->vm_area != NULL){
        // Initiaializing dummy
        struct vm_area * dum_vma = os_alloc(sizeof(struct vm_area));
        Init_VMA(dum_vma, MMAP_AREA_START, MMAP_AREA_START + NODE_UNIT, 0x0);
        new_ctx->vm_area = dum_vma;

        struct vm_area * curr_new_vma = new_ctx->vm_area;
        struct vm_area * curr_vma = ctx->vm_area->vm_next;
        
        while (curr_vma != NULL){
            struct vm_area * new_vma = os_alloc(sizeof(struct vm_area));
            Init_VMA(new_vma, curr_vma->vm_start, curr_vma->vm_end, curr_vma->access_flags);
            curr_new_vma->vm_next = new_vma;
            curr_new_vma = new_vma;
            curr_vma = curr_vma->vm_next;
        }
     }
     else{
        new_ctx->vm_area = NULL;
     }

     // creating a new page table
     new_ctx->pgd = os_pfn_alloc(OS_PT_REG);
     struct vm_area * curr_vma = ctx->vm_area;
     while (curr_vma != NULL){
         for (u64 addr = curr_vma->vm_start; addr < curr_vma->vm_end; addr += NODE_UNIT){
            Form_PT(addr, ctx, new_ctx);
        }
        curr_vma = curr_vma->vm_next;
     }
     for (u64 addr = ctx->mms[MM_SEG_CODE].start; addr < ctx->mms[MM_SEG_CODE].next_free; addr += NODE_UNIT){ 
        Form_PT(addr, ctx, new_ctx);
     }
     for (u64 addr = ctx->mms[MM_SEG_DATA].start; addr < ctx->mms[MM_SEG_DATA].next_free; addr += NODE_UNIT){
        Form_PT(addr, ctx, new_ctx);
     }
     for (u64 addr = ctx->mms[MM_SEG_RODATA].start; addr < ctx->mms[MM_SEG_RODATA].next_free; addr += NODE_UNIT){
        Form_PT(addr, ctx, new_ctx);
     }
     for (u64 addr = ctx->mms[MM_SEG_STACK].next_free - NODE_UNIT; addr < ctx->mms[MM_SEG_STACK].end; addr += NODE_UNIT){
        Form_PT(addr, ctx, new_ctx);
     }

     pid = new_ctx->pid;

     /*--------------------- Your code [end] ----------------*/
     
     /*
     * The remaining part must not be changed
     */
    copy_os_pts(ctx->pgd, new_ctx->pgd);
    do_file_fork(new_ctx);
    setup_child_context(new_ctx);
    return pid;
}



/* Cow fault handling, for the entire user address space
 * For address belonging to memory segments (i.e., stack, data) 
 * it is called when there is a CoW violation in these areas. 
 *
 * For vm areas, your fault handler 'vm_area_pagefault'
 * should invoke this function
 * */

 long handle_cow_fault(struct exec_context *current, u64 vaddr, int access_flags)
 {
    u64 *p_ptr = osmap(current->pgd);
    u64 Page[5];
    Page_val(vaddr,Page);
    for(int i=0 ; i<3 ;i++){
        if(access_flags == PROT_READ|PROT_WRITE)
        {
           p_ptr[Page[i]] |= 0x8;
        }
        p_ptr = osmap(p_ptr[Page[i]]>>0xC);
    }
    u64 new_pfn = os_pfn_alloc(USER_REG);
    u64 old_pfn = p_ptr[Page[3]] >> 0xC;
   
    memcpy((u64 *)osmap(new_pfn),(u64 *)osmap(old_pfn),NODE_UNIT);
 
    p_ptr[Page[3]] = ( new_pfn << 0xC ) | 0x11;
 
    if(access_flags == PROT_READ|PROT_WRITE){
        p_ptr[Page[3]] |= 0x8;
    }
    else{
        p_ptr[Page[3]] &= ~(0x8);
    }
 
    put_pfn(old_pfn);
 
    if(get_pfn_refcount(old_pfn)==0){
        os_pfn_free(USER_REG,old_pfn);
    }
    asm volatile("invlpg (%0);" ::"r"(vaddr) : "memory");
    return 1;
}
