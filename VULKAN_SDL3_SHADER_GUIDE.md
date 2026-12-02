# Guide to GLSL Shaders with SDL3 GPU API (Vulkan Backend)
This document describes how to write and integrate GLSL shaders for use with the SDL3 GPU API, assuming the Vulkan backend is active and shaders will be compiled to SPIR-V.

## Overview
The SDL3 GPU API abstracts differences between Vulkan, D3D12, and Metal. When the backend is Vulkan, GLSL shaders must be compiled to SPIR-V (via glslangValidator or SDL_shadercross). SDL3 enforces strict resource layout conventions that must be followed for the pipeline to work correctly.

### Layout Convention for SPIR-V (GLSL)
Unlike raw Vulkan, where you're free to define set and binding, the SDL3 GPU API reserves specific set ranges for each shader stage. This guarantees portability across backends.

### Vertex Shader
|Resource|Type|Set|Binding|
| --- | --- | --- |
|Samplers, Storage Textures, Storage Buffers|0|0, 1, 2... (no gaps)|
|Uniform Buffers (uniform data)|1|0, 1, 2... (no gaps)|

### Fragment Shader
| Resource Type | Set | Binding |
| --- | --- | --- |
| Samplers, Storage Textures, Storage Buffers | 2 | 0, 1, 2... (no gaps) |
| Uniform Buffers (uniform data) | 3 | 0, 1, 2... (no gaps) |

Important rules:

The first resource in each set must have binding = 0.
Bindings must be consecutive (no "holes").

Within set 0 (vertex) and set 2 (fragment), the order is: samplers first, then storage textures, then storage buffers.

The binding order must match the order in which you call SDL_BindGPU*Samplers(), SDL_Bind*StorageTextures(), and SDL_Bind*StorageBuffers() in C code.

Vertex Shader Layout Example
```glsl
#version 450

// Set 0: Samplers first, then storage buffers
layout(set = 0, binding = 0) uniform sampler2D texSampler;
layout(set = 0, binding = 1) buffer VertexBuffer { vec3 positions[]; };

// Set 1: Uniform data
layout(set = 1, binding = 0) uniform Uniforms {
    mat4 mvp;
} ubo;
```

Fragment Shader Layout Example

```glsl
#version 450

// Set 2: Samplers and storage textures
layout(set = 2, binding = 0) uniform sampler2D albedoTexture;
layout(set = 2, binding = 1) uniform image2D outputImage;

// Set 3: Uniform data
layout(set = 3, binding = 0) uniform Material {
    vec4 baseColor;
} material;
```

### Sending Data to Shaders
Uniform Data (Uniform Buffers)
Uniform data is ideal for transformation matrices, material parameters, and other values that remain constant during a draw call. In SDL3, you create an SDL_GPUBuffer with SDL_GPU_BUFFERUSAGE_GRAPHICS usage and bind it to the appropriate uniform slot.

### Vertex Shader (Set 1):

```glsl
layout(set = 1, binding = 0) uniform VertexUniforms {
    mat4 model;
    mat4 view;
    mat4 projection;
} ubo;

void main() {
    gl_Position = ubo.projection * ubo.view * ubo.model * vec4(aPosition, 1.0);
}
```
### Fragment Shader (Set 3):       

```glsl
layout(set = 3, binding = 0) uniform FragmentUniforms {
    vec4 color;
    float roughness;
} ubo;

layout(location = 0) out vec4 outColor;

void main() {
    outColor = ubo.color;
}
```

### Vertex Attributes (Vertex Inputs)
To send per-vertex data, you define layout(location = N) in the vertex shader and configure SDL_GPUVertexInputState in the pipeline to match.

```glsl
// Vertex Shader
layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec2 aTexCoord;
layout(location = 2) in vec3 aNormal;

layout(location = 0) out vec2 vTexCoord;
layout(location = 1) out vec3 vNormal;

void main() {
    vTexCoord = aTexCoord;
    vNormal = aNormal;
    gl_Position = vec4(aPosition, 1.0);
}
```

In SDL_GPUGraphicsPipelineCreateInfo, you define vertex_input_state with SDL_GPUVertexBufferDescription and SDL_GPUVertexAttribute pointing to the same location and corresponding formats.

Passing Data from Vertex to Fragment Shader
Use out variables in the vertex shader and in variables in the fragment shader with the same name and type. SDL3/Vulkan will handle interpolation automatically.

```glsl
// Vertex Shader
layout(location = 0) out vec2 vTexCoord;
layout(location = 1) out vec3 vNormal;

// Fragment Shader
layout(location = 0) in vec2 vTexCoord;
layout(location = 1) in vec3 vNormal;
Vulkan Built-in Variables
```

GLSL for Vulkan exposes special variables that don't need to be explicitly declared.

### Vertex Shader

|Variable|Type|Description|
| --- | --- | --- |
|gl_Position|vec4 (output)|Vertex position in clip space. Mandatory to write.|
|gl_VertexIndex|int (input)|Index of the current vertex (useful for drawing without a vertex buffer).|
|gl_InstanceIndex|int (input)|Index of the current instance.|

Note on gl_Position: SDL3 uses a left-handed coordinate system (like D3D12/Metal) and automatically converts to the Vulkan standard (which has inverted Y in NDC) behind the scenes. Therefore, there is no need to manually invert Y in the shader. 

### Fragment Shader
|Variable|Type|Description|
| --- | --- | --- |
|gl_FragCoord|vec4 (input)|Fragment coordinates in the window (x, y in pixels, z = depth, w = 1/w_clip).|
|gl_FrontFacing|bool (input)|true if the face is front-facing (useful for normal mapping/two-sided |rendering).|
|gl_FragDepth|float (output)|Fragment depth (optional; if not written, uses gl_FragCoord.z).|
Color Outputs: In Vulkan/SPIR-V, you declare your own outputs as layout(location = N) out vec4. The old OpenGL gl_FragColor does not exist in modern SPIR-V.

```glsl
// Fragment Shader
layout(location = 0) out vec4 outColor;

void main() {
    outColor = vec4(1.0, 0.0, 0.0, 1.0);
}
```

Integration with C Code (SDL3)
Shader Creation
When creating a shader via SDL_CreateGPUShader, you must fill in SDL_GPUShaderCreateInfo with:

format: SDL_GPU_SHADERFORMAT_SPIRV

stage: SDL_GPU_SHADERSTAGE_VERTEX or SDL_GPU_SHADERSTAGE_FRAGMENT

code: pointer to the compiled SPIR-V bytecode

num_samplers, num_storage_textures, num_storage_buffers, num_uniform_buffers: must match exactly what the shader declares.

Tip from the official documentation: If possible, use shader reflection (via spirv-cross or similar tools) to automatically extract these numbers from the SPIR-V, rather than filling them in manually. The API does not validate layout at runtime in a user-friendly way, and errors here are the most common cause of failures.

Structure Example (C)
```c
SDL_GPUShaderCreateInfo vertInfo = {
    .code = spirvVertexCode,
    .code_size = spirvVertexSize,
    .entrypoint = "main",
    .format = SDL_GPU_SHADERFORMAT_SPIRV,
    .stage = SDL_GPU_SHADERSTAGE_VERTEX,
    .num_samplers = 0,
    .num_storage_textures = 0,
    .num_storage_buffers = 0,
    .num_uniform_buffers = 1  // Set 1, binding 0
};
SDL_GPUShader *vertShader = SDL_CreateGPUShader(device, &vertInfo);
```

### Summary of Best Practices
Respect the reserved Sets: Vertex uses 0 (resources) and 1 (uniforms); Fragment uses 2 (resources) and 3 (uniforms).

Consecutive bindings: Always start at 0 and leave no gaps.

Order within a Set: Samplers → Storage Textures → Storage Buffers.

gl_Position is mandatory in the vertex shader.

Do not use gl_FragColor: Declare your own output with layout(location = 0) out vec4.

Compile to SPIR-V with glslangValidator -V or SDL_shadercross.

Verify the counters in SDL_GPUShaderCreateInfo — they must match the shader declarations.