#version 450
layout(set = 0, binding = 0) uniform sampler2D image;
layout(push_constant) uniform Constants {
  vec4 scale, bias;
  uint encode, opaque, premultiplied;
};
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 color;
void main() {
  vec4 c = texture(image, uv);
  if (opaque != 0) c.a = 1.0;
  c = c * scale + bias;
  vec3 s = clamp(c.rgb, 0.0, 1.0);
  if (encode != 0) s = mix(s * 12.92, 1.055 * pow(s, vec3(1.0 / 2.4)) - 0.055, step(0.0031308, s));
  float a = clamp(c.a, 0.0, 1.0);
  color = vec4(premultiplied != 0 ? s : s * a, a);
}
