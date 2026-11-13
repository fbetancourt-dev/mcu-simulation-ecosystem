rx_ss = ss.source_set()
rx_ss.add(when: 'CONFIG_RX_GDBSIM', if_true: files('rx-gdbsim.c'))
rx_ss.add(when: 'CONFIG_RX62N_MCU', if_true: files('rx62n.c'))
rx_ss.add(when: 'CONFIG_RX_PORT', if_true: files('rx_port.c'))
rx_ss.add(when: 'CONFIG_RX_DMACA', if_true: files('rx_dmaca.c'))
rx_ss.add(when: 'CONFIG_RX_EDMAC', if_true: files('rx_edmac.c'))
rx_ss.add(when: 'CONFIG_RX_ANALOG', if_true: files('rx_analog.c'))
rx_ss.add(when: 'CONFIG_RX_ELC', if_true: files('rx_elc.c'))
rx_ss.add(when: 'CONFIG_RX_DTC', if_true: files('rx_dtc.c'))
rx_ss.add(when: 'CONFIG_RX_USBF', if_true: files('rx_usbf.c'))
rx_ss.add(when: 'CONFIG_RX_MPU', if_true: files('rx_mpu.c'))
rx_ss.add(when: 'CONFIG_RX_FACI', if_true: files('rx_faci.c'))
rx_ss.add(when: 'CONFIG_RX66N_MCU', if_true: files('rx66n.c'))

rx_ss.add(when: 'CONFIG_TARGET_BOARD_RX66N', if_true: files('target-board-rx66n.c'))

hw_arch += {'rx': rx_ss}

