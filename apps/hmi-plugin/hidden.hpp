// names shared between the plugin's files stay out of the dynamic symbol table
#ifndef HMI_PLUGIN_HIDDEN_HPP
#define HMI_PLUGIN_HIDDEN_HPP
#define AA_HIDDEN __attribute__((visibility("hidden")))
#endif
