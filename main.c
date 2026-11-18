#include <SDL3/SDL.h>
#include <SDL3/SDL_gpu.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Vertex structure for our geometry
typedef struct {
    float x, y, z;
    float r, g, b, a;
} Vertex;

int main(int argc, char* argv[]) {
    SDL_Window* window = NULL;
    SDL_GPUDevice* device = NULL;
    SDL_GPUCommandBuffer* command_buffer = NULL;
    SDL_GPURenderPass* render_pass = NULL;
    SDL_GPUTexture* target = NULL;
    
    // Initialize SDL
    if (SDL_Init(SDL_INIT_VIDEO) < 0) {
        printf("SDL could not initialize! SDL_Error: %s\n", SDL_GetError());
        return 1;
    }
    
    // Create window
    window = SDL_CreateWindow("SDL3 GPU Demo: Tree on Platform", 800, 600, 0);
    if (!window) {
        printf("Window could not be created! SDL_Error: %s\n", SDL_GetError());
        return 1;
    }
    
    // Create GPU device
    device = SDL_CreateGPUDevice(0, &(SDL_GPUDeviceCreationInfo){
        .debug_mode = SDL_TRUE,
        .shader_debugging = SDL_TRUE
    });
    if (!device) {
        printf("GPU device could not be created! SDL_Error: %s\n", SDL_GetError());
        return 1;
    }
    
    // Get the window surface
    SDL_Surface* surface = SDL_GetWindowSurface(window);
    if (!surface) {
        printf("Window surface could not be created! SDL_Error: %s\n", SDL_GetError());
        return 1;
    }
    
    // Create GPU texture from surface
    target = SDL_CreateGPUTextureFromSurface(device, surface);
    if (!target) {
        printf("GPU texture could not be created! SDL_Error: %s\n", SDL_GetError());
        return 1;
    }
    
    // Create vertex buffers for platform and tree
    // Platform vertices (rectangle)
    Vertex platform_vertices[4] = {
        {200.0f, 400.0f, 0.0f, 0.6f, 0.4f, 0.2f, 1.0f}, // Brown platform - top-left
        {600.0f, 400.0f, 0.0f, 0.6f, 0.4f, 0.2f, 1.0f}, // Brown platform - top-right
        {600.0f, 450.0f, 0.0f, 0.6f, 0.4f, 0.2f, 1.0f}, // Brown platform - bottom-right
        {200.0f, 450.0f, 0.0f, 0.6f, 0.4f, 0.2f, 1.0f}  // Brown platform - bottom-left
    };
    
    // Trunk vertices (rectangle)
    Vertex trunk_vertices[4] = {
        {380.0f, 300.0f, 0.0f, 0.5f, 0.3f, 0.1f, 1.0f}, // Brown trunk - top-left
        {420.0f, 300.0f, 0.0f, 0.5f, 0.3f, 0.1f, 1.0f}, // Brown trunk - top-right
        {420.0f, 400.0f, 0.0f, 0.5f, 0.3f, 0.1f, 1.0f}, // Brown trunk - bottom-right
        {380.0f, 400.0f, 0.0f, 0.5f, 0.3f, 0.1f, 1.0f}  // Brown trunk - bottom-left
    };
    
    // Leaves vertices (triangle)
    Vertex leaves_vertices[3] = {
        {400.0f, 250.0f, 0.0f, 0.1f, 0.6f, 0.1f, 1.0f}, // Green leaves - top
        {330.0f, 330.0f, 0.0f, 0.1f, 0.6f, 0.1f, 1.0f}, // Green leaves - bottom-left
        {470.0f, 330.0f, 0.0f, 0.1f, 0.6f, 0.1f, 1.0f}  // Green leaves - bottom-right
    };
    
    // Create GPU buffers
    SDL_GPUBufferCreateInfo buffer_info = {0};
    buffer_info.usage = SDL_GPU_BUFFERUSAGE_VERTEX;
    
    // Platform vertex buffer
    buffer_info.size = sizeof(platform_vertices);
    SDL_GPUBuffer* platform_buffer = SDL_CreateGPUBuffer(device, &buffer_info);
    
    // Trunk vertex buffer
    buffer_info.size = sizeof(trunk_vertices);
    SDL_GPUBuffer* trunk_buffer = SDL_CreateGPUBuffer(device, &buffer_info);
    
    // Leaves vertex buffer
    buffer_info.size = sizeof(leaves_vertices);
    SDL_GPUBuffer* leaves_buffer = SDL_CreateGPUBuffer(device, &buffer_info);
    
    // Upload data to buffers
    SDL_UploadToGPUBuffer(platform_buffer, 0, platform_vertices, sizeof(platform_vertices));
    SDL_UploadToGPUBuffer(trunk_buffer, 0, trunk_vertices, sizeof(trunk_vertices));
    SDL_UploadToGPUBuffer(leaves_buffer, 0, leaves_vertices, sizeof(leaves_vertices));
    
    // Create pipeline
    SDL_GPUPipelineCreateInfo pipeline_info = {0};
    
    // Vertex shader source (inline)
    const char* vertex_shader_source = 
        "#version 460\n"
        "layout (location = 0) in vec3 a_position;\n"
        "layout (location = 1) in vec4 a_color;\n"
        "layout (location = 0) out vec4 v_color;\n"
        "void main()\n"
        "{\n"
        "    gl_Position = vec4(a_position, 1.0f);\n"
        "    v_color = a_color;\n"
        "}\n";
    
    // Fragment shader source (inline)
    const char* fragment_shader_source = 
        "#version 460\n"
        "layout (location = 0) in vec4 v_color;\n"
        "layout (location = 0) out vec4 out_color;\n"
        "void main()\n"
        "{\n"
        "    out_color = v_color;\n"
        "}\n";
    
    // Create shaders
    SDL_GPUShaderCreateInfo shader_info = {0};
    shader_info.entrypoint = "main";
    shader_info.format = SDL_GPU_SHADERFORMAT_GLSL;
    
    // Vertex shader
    shader_info.code = (Uint8*)vertex_shader_source;
    shader_info.code_size = strlen(vertex_shader_source);
    shader_info.stage = SDL_GPU_SHADERSTAGE_VERTEX;
    SDL_GPUShader* vertex_shader = SDL_CreateGPUShader(device, &shader_info);
    
    // Fragment shader
    shader_info.code = (Uint8*)fragment_shader_source;
    shader_info.code_size = strlen(fragment_shader_source);
    shader_info.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
    SDL_GPUShader* fragment_shader = SDL_CreateGPUShader(device, &shader_info);
    
    if (!vertex_shader || !fragment_shader) {
        printf("Failed to create shaders!\n");
        return 1;
    }
    
    // Set up vertex attributes
    SDL_GPUVertexAttribute attributes[2];
    attributes[0].buffer_slot = 0;
    attributes[0].location = 0;
    attributes[0].format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3;
    attributes[0].offset = 0;
    
    attributes[1].buffer_slot = 0;
    attributes[1].location = 1;
    attributes[1].format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4;
    attributes[1].offset = sizeof(float) * 3;
    
    // Vertex buffer descriptions
    SDL_GPUVertexBufferDescription vertex_buffer_desc[1];
    vertex_buffer_desc[0].slot = 0;
    vertex_buffer_desc[0].input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;
    vertex_buffer_desc[0].instance_step_rate = 0;
    vertex_buffer_desc[0].pitch = sizeof(Vertex);
    
    // Pipeline configuration
    pipeline_info.vertex_shader = vertex_shader;
    pipeline_info.fragment_shader = fragment_shader;
    pipeline_info.vertex_input_state.num_vertex_attributes = 2;
    pipeline_info.vertex_input_state.vertex_attributes = attributes;
    pipeline_info.vertex_input_state.num_vertex_buffers = 1;
    pipeline_info.vertex_input_state.vertex_buffer_descriptions = vertex_buffer_desc;
    pipeline_info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLE_STRIP;
    
    // Create pipeline
    SDL_GPUPipeline* pipeline = SDL_CreateGPUPipeline(device, &pipeline_info);
    
    if (!pipeline) {
        printf("Failed to create pipeline! SDL_Error: %s\n", SDL_GetError());
        return 1;
    }
    
    // Main loop
    SDL_Event event;
    SDL_bool quit = SDL_FALSE;
    
    while (!quit) {
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT) {
                quit = SDL_TRUE;
            }
        }
        
        // Acquire command buffer
        command_buffer = SDL_AcquireGPUCommandBuffer(device);
        if (!command_buffer) {
            printf("Failed to acquire command buffer!\n");
            break;
        }
        
        // Begin render pass
        render_pass = SDL_BeginGPURenderPass(command_buffer, target, 
            &(SDL_GPURenderPassColorAttachment){
                .load_op = SDL_GPU_LOADOP_CLEAR,
                .clear_color = {0.2f, 0.3f, 0.4f, 1.0f}, // Dark blue background
                .resolve_target = NULL
            }, 1);
        
        // Bind pipeline
        SDL_BindGPUPipeline(command_buffer, pipeline);
        
        // Bind platform vertex buffer
        SDL_BindGPUVertexBuffers(command_buffer, 0, &(SDL_GPUVertexBufferBinding){
            .buffer = platform_buffer,
            .offset = 0
        }, 1);
        
        // Draw platform (4 vertices)
        SDL_DrawGPUVertexCount(command_buffer, 4, 1, 0, 0);
        
        // Bind trunk vertex buffer
        SDL_BindGPUVertexBuffers(command_buffer, 0, &(SDL_GPUVertexBufferBinding){
            .buffer = trunk_buffer,
            .offset = 0
        }, 1);
        
        // Draw trunk (4 vertices)
        SDL_DrawGPUVertexCount(command_buffer, 4, 1, 0, 0);
        
        // Bind leaves vertex buffer
        SDL_BindGPUVertexBuffers(command_buffer, 0, &(SDL_GPUVertexBufferBinding){
            .buffer = leaves_buffer,
            .offset = 0
        }, 1);
        
        // Draw leaves (3 vertices)
        SDL_DrawGPUVertexCount(command_buffer, 3, 1, 0, 0);
        
        // End render pass
        SDL_EndGPURenderPass(render_pass);
        
        // Submit command buffer
        SDL_SubmitGPUCommandBuffer(command_buffer);
        
        // Present the frame
        SDL_PresentGPUTexture(device, target);
    }
    
    // Cleanup
    SDL_ReleaseGPUPipeline(device, pipeline);
    SDL_ReleaseGPUBuffer(device, platform_buffer);
    SDL_ReleaseGPUBuffer(device, trunk_buffer);
    SDL_ReleaseGPUBuffer(device, leaves_buffer);
    SDL_ReleaseGPUShader(device, vertex_shader);
    SDL_ReleaseGPUShader(device, fragment_shader);
    SDL_ReleaseGPUTexture(device, target);
    SDL_ReleaseGPUDevice(device);
    SDL_DestroyWindow(window);
    SDL_Quit();
    
    return 0;
}
