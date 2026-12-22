// Starts the counters of a new pair of pictures
layout(local_size_x = 1) in;
layout(std430, binding = 0) writeonly buffer Stats { uint sad; uint mag; uint diff; uint count; uint camera; };
void main() {
    sad = 0u;
    mag = 0u;
    diff = 0u;
    count = 0u;
    camera = 0xFFFFFFFFu;
}
