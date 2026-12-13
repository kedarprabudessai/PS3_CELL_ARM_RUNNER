// Dusk's host ABI. These numbers are local to our own test application.
enum { LAB_RUN_LAYERS=1, LAB_SUBMIT_FIFO=2 };
static void run_layers(void);
static void submit_fifo(void);
static void service(L id){
    switch(id){
    case LAB_RUN_LAYERS: run_layers();break;
    case LAB_SUBMIT_FIFO: submit_fifo();break;
    default:MUST(0);
    }
}
