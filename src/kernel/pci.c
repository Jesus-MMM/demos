#include "kernel/pci.h"
#include "drivers/serial.h"

#define PCI_DATA_PORT 0xCFC
#define PCI_COMMAND_PORT 0xCF8

uint32_t pci_read(uint16_t bus, uint16_t device, uint16_t funtion, uint32_t register_offset)
{
    uint32_t id = (0x1U << 31U) | ((bus & 0xFFU) << 16U) | ((device & 0x1FU) << 11U) |
                  ((funtion & 0x07U) << 8U) | (register_offset & 0xFCU);

    outl(PCI_COMMAND_PORT, id);

    uint32_t result = inl(PCI_DATA_PORT);

    return result >> (8 * (register_offset % 4));
}

uint32_t pci_write(uint16_t bus, uint16_t device, uint16_t funtion,
                   uint32_t register_offset, // NOLINT(bugprone-easily-swappable-parameters)
                   uint32_t value)
{
    uint32_t id = (0x1U << 31U) | ((bus & 0xFFU) << 16U) | ((device & 0x1FU) << 11U) |
                  ((funtion & 0x07U) << 8U) | (register_offset & 0xFCU);

    outl(PCI_COMMAND_PORT, id);
    outl(PCI_DATA_PORT, value);

    return 0;
}

bool device_has_functions(uint32_t bus, uint16_t device)
{
    return (pci_read(bus, device, 0, 0x0E) & (1U << 7U)) != 0;
}

static void select_drivers_for_function(uint16_t bus, uint16_t device, uint16_t function,
                                        driver_manager_t *manager)
{
    pci_device_descriptor pci_device;
    get_device_descriptor(bus, device, function, &pci_device);

    if (pci_device.vendor_id == 0x0000 || pci_device.vendor_id == 0xFFFF) {
        return;
    }

    for (int bar_num = 0; bar_num < 6; bar_num++) {
        base_address_register bar;
        get_address_register(bus, device, function, bar_num, &bar);

        if (bar.address && (bar.type == input_output)) {
            pci_device.port_base = (uint32_t)bar.address;
        }

        driver_t *driver = get_driver(&pci_device);
        if (driver) {
            driver_manager_add(manager, driver);
        }
    }

    serial_write_string(COM1_BASE_ADDRESS, "[PCI] B:", 8);
    serial_write_u8(COM1_BASE_ADDRESS, bus);
    serial_write_string(COM1_BASE_ADDRESS, " D:", 3);
    serial_write_u8(COM1_BASE_ADDRESS, device);
    serial_write_string(COM1_BASE_ADDRESS, " F:", 3);
    serial_write_u8(COM1_BASE_ADDRESS, function);
    serial_write_string(COM1_BASE_ADDRESS, " V:", 3);
    serial_write_hex16(COM1_BASE_ADDRESS, pci_device.vendor_id);
    serial_write_string(COM1_BASE_ADDRESS, " DEV:", 5);
    serial_write_hex16(COM1_BASE_ADDRESS, pci_device.device_id);
    serial_write(COM1_BASE_ADDRESS, '\n');
}

void select_drivers(driver_manager_t *manager)
{
    serial_write_string(COM1_BASE_ADDRESS, "[PCI] scan start\n", 17);

    for (uint16_t bus = 0; bus < 256; bus++) {
        for (uint16_t device = 0; device < 32; device++) {
            uint16_t vid = (uint16_t)pci_read(bus, device, 0, 0x00);
            if (vid == 0x0000 || vid == 0xFFFF) {
                continue;
            }

            int num_functions = device_has_functions(bus, device) ? 8 : 1;
            for (int function = 0; function < num_functions; function++) {
                select_drivers_for_function(bus, device, (uint16_t)function, manager);
            }
        }
    }
    serial_write_string(COM1_BASE_ADDRESS, "[PCI] scan done\n", 16);
}

void get_address_register(uint16_t bus, uint16_t device, uint16_t funtion,
                                        uint16_t bar, base_address_register *out)
{
    out->type = memory_mapping;
    out->address = (uint8_t *)0;
    out->size = 0;
    out->prefetchable = false;

    uint32_t header_type = pci_read(bus, device, funtion, 0x0E) & 0x7FU;
    uint32_t max_bars = 6 - (4 * header_type);
    if (bar >= max_bars) {
        return;
    }

    uint32_t bar_value = pci_read(bus, device, funtion, 0x10 + (4 * bar));
    out->type = (bar_value & 0x1U) ? input_output : memory_mapping;

    if (out->type == memory_mapping) {
        /* TODO: report BAR size for 32-bit (case 0), 20-bit (case 1) and
         * 64-bit (case 2) memory-mapped registers */
    } else /* InputOutput */ {
        out->address = (uint8_t *)(bar_value & ~0x3U); // NOLINT(performance-no-int-to-ptr)
        out->prefetchable = false;
    }
}

driver_t *get_driver(pci_device_descriptor *device)
{
    driver_t *driver = (driver_t *)0;

    if (device->vendor_id == 0x1022 && device->device_id == 0x2000) { /* AMD am79c973 */
        serial_write_string(COM1_BASE_ADDRESS, "[PCI] AMD am79c973 ", 19);
    }

    if (device->class_id == 0x03 && device->sub_class_id == 0x00) { /* graphics VGA */
        serial_write_string(COM1_BASE_ADDRESS, "[PCI] VGA ", 10);
    }

    return driver;
}

void get_device_descriptor(uint16_t bus, uint16_t device, uint16_t funtion,
                           pci_device_descriptor *out)
{
    out->bus = bus;
    out->device = device;
    out->funtion = funtion;

    out->vendor_id = pci_read(bus, device, funtion, 0x00);
    out->device_id = pci_read(bus, device, funtion, 0x02);

    out->class_id = pci_read(bus, device, funtion, 0x0b);
    out->sub_class_id = pci_read(bus, device, funtion, 0x0a);
    out->interface_id = pci_read(bus, device, funtion, 0x09);

    out->revision = pci_read(bus, device, funtion, 0x08);
    out->interrupt = pci_read(bus, device, funtion, 0x3c);
}