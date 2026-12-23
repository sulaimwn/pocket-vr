#version 450
layout(location = 0) in vec4 position;
layout(location = 1) in vec2 texcoord;
layout(location = 0) out vec2 uv;
void main() {
  gl_Position = vec4(position.x, -position.y, position.z, position.w);
  uv = texcoord;
}
