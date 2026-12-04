#ifndef IOS_SHIM_MACH_MACH_VM_H
#define IOS_SHIM_MACH_MACH_VM_H

#include <mach/mach.h>
#include <mach/vm_map.h>

static inline kern_return_t mach_vm_allocate(vm_map_t target,
                                             mach_vm_address_t* address,
                                             mach_vm_size_t size, int flags) {
  vm_address_t a = (vm_address_t)(*address);
  kern_return_t kr = vm_allocate(target, &a, (vm_size_t)size, flags);
  *address = (mach_vm_address_t)a;
  return kr;
}

#endif
